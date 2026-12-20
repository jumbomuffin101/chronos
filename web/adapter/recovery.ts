import {
  constants,
  openSync,
  closeSync,
  fsyncSync,
  fstatSync,
  readFileSync,
} from "node:fs";
import { timingSafeEqual } from "node:crypto";
import { dirname } from "node:path";
import { Type, frame, uint, type Frame, decode } from "./protocol";
import type { BrowserCommand } from "./messages";

export type Notice = Record<string, string | number | boolean>;
type Intent = {
  bytes: Buffer;
  browserId: string;
  client: string;
  result?: number;
};
type OrderCommand = Extract<
  BrowserCommand,
  { type: "order.submit" | "order.cancel" }
>;

function privateFile(path: string) {
  const fd = openSync(
    path,
    constants.O_RDONLY | constants.O_NOFOLLOW | constants.O_NONBLOCK,
  );
  try {
    const st = fstatSync(fd);
    if (
      !st.isFile() ||
      st.nlink !== 1 ||
      st.uid !== process.geteuid?.() ||
      (st.mode & 0o777) !== 0o600 ||
      st.size > 2048
    )
      throw Error("invalid operator file");
    return readFileSync(fd, "utf8").replace(/\n$/, "");
  } finally {
    closeSync(fd);
  }
}

export function loadRecovery(
  env: Readonly<Record<string, string | undefined>>,
) {
  const epoch = env.CHRONOS_EPOCH,
    keys = env.CHRONOS_KEYS,
    access = env.CHRONOS_ACCESS_FILE;
  if (epoch === undefined && keys === undefined && access === undefined) return;
  if (!epoch || !/^[a-f0-9]{32}$/.test(epoch) || !keys || !access)
    throw Error("incomplete durable profile");
  const code = privateFile(access);
  if (!/^[0-9a-f]{64}$/.test(code) || /^0+$/.test(code))
    throw Error("invalid operator code");
  const credentials = new Map<bigint, Buffer>();
  const seen = new Set([code]);
  for (const line of privateFile(keys).split("\n")) {
    const pair = /^([1-9][0-9]*) ([a-fA-F0-9]{64})$/.exec(line);
    if (!pair) throw Error("invalid gateway credentials");
    const id = uint(pair[1]),
      token = pair[2].toLowerCase();
    if (
      credentials.has(id) ||
      seen.has(token) ||
      /^0+$/.test(token) ||
      credentials.size >= 16
    )
      throw Error("invalid gateway credentials");
    seen.add(token);
    credentials.set(id, Buffer.from(token, "hex"));
  }
  if (!credentials.has(1n) || !credentials.has(2n))
    throw Error("missing demo principals");
  // A second process lacks the original intent and receipt history. Leave a
  // refusal marker beside the operator file, outside gateway storage. It
  // contains no credentials and can never authorize gateway continuation.
  const dir = openSync(
    dirname(access),
    constants.O_RDONLY | constants.O_DIRECTORY | constants.O_NOFOLLOW,
  );
  try {
    const st = fstatSync(dir);
    if (st.uid !== process.geteuid?.() || (st.mode & 0o022) !== 0)
      throw Error("unsafe operator directory");
    const marker = openSync(access + "." + epoch + ".used", "wx", 0o600);
    try {
      fsyncSync(marker);
    } finally {
      closeSync(marker);
    }
    fsyncSync(dir);
  } finally {
    closeSync(dir);
  }
  return new Recovery(epoch, credentials, Buffer.from(code, "hex"));
}

// One operator and one in-memory client history for a single gateway epoch.
// Never derive a new trading request from a reconnect or health message.
export class Recovery {
  private active = false;
  private requests = new Map<bigint, Intent>();
  private history: Notice[] = [];
  private sequence = 0n;
  private lastReport?: Frame;
  private received = 0n;
  private current?: bigint;
  private confirming?: bigint;
  private liveSymbols = new Set<number>();
  private resultWait = new Set<bigint>();
  constructor(
    readonly epoch: string,
    private keys: Map<bigint, Buffer>,
    private access: Buffer,
  ) {}
  acquire(code: unknown) {
    if (
      this.active ||
      typeof code !== "string" ||
      !/^[a-f0-9]{64}$/.test(code) ||
      !timingSafeEqual(Buffer.from(code, "hex"), this.access)
    )
      return false;
    this.active = true;
    return true;
  }
  release() {
    this.active = false;
    this.resetTransport();
  }
  resetTransport() {
    this.current = undefined;
    this.confirming = undefined;
    this.liveSymbols.clear();
    this.resultWait.clear();
  }
  hello(id: bigint) {
    const payload = Buffer.alloc(56);
    payload.writeBigUInt64BE(id);
    Buffer.from(this.epoch, "hex").copy(payload, 8);
    this.keys.get(id)!.copy(payload, 24);
    return frame(Type.Hello, 0n, payload, 4);
  }
  market(message: Notice) {
    const sym = message.symbol as number;
    if (message.type === "market.snapshot") this.liveSymbols.add(sym);
    if (message.type === "market.status" || message.type === "market.gap")
      this.liveSymbols.delete(sym);
  }
  forget(sym: number) {
    this.liveSymbols.delete(sym);
  }
  restore(emit: (n: Notice) => void) {
    emit({
      type: "recovery.restore",
      epoch: this.epoch,
      count: this.requests.size,
    });
    for (const event of this.history) emit({ ...event, archived: true });
  }
  submit(
    command: OrderCommand,
    encode: (id: bigint) => Buffer,
    send: (data: Buffer) => void,
  ) {
    if (
      !this.liveSymbols.size ||
      this.resultWait.size ||
      this.current !== undefined ||
      this.confirming !== undefined ||
      (command.type === "order.submit" && !this.liveSymbols.has(command.symbol))
    )
      throw Error("Wait for a live snapshot and reconciliation.");
    if (
      this.requests.size >= 128 ||
      [...this.requests.values()].some(
        (v) =>
          v.browserId === command.browserId ||
          (command.type === "order.submit" &&
            v.bytes[5] === Type.Submit &&
            v.client === command.clientOrderId),
      )
    )
      throw Error("Duplicate or exhausted session request");
    const id = BigInt(this.requests.size + 1);
    const bytes = encode(id);
    bytes[4] = 4;
    const intent = {
      bytes,
      browserId: command.browserId,
      client: command.clientOrderId,
    };
    this.requests.set(id, intent);
    this.history.push({ ...command });
    this.resultWait.add(id);
    send(bytes);
  }
  retry(send: (data: Buffer) => void) {
    for (const [id, intent] of this.requests)
      if (intent.result === undefined) {
        this.resultWait.add(id);
        send(intent.bytes);
      }
  }
  handle(f: Frame, emit: (n: Notice) => void, send: (data: Buffer) => void) {
    if (f.type === Type.ReportAck) {
      if (
        this.confirming !== f.requestId ||
        f.payload.readBigUInt64BE() !== this.confirming
      )
        throw Error("unexpected receipt");
      this.confirming = undefined;
      return;
    }
    const intent = this.requests.get(f.requestId);
    if (!intent) throw Error("unknown request");
    const msg = decode(f);
    if (msg.clientOrderId !== intent.client) throw Error("mismatched order");
    if (f.type === Type.OrderAck) {
      const code = f.payload[8];
      if (
        !this.resultWait.delete(f.requestId) ||
        code > 16 ||
        f.payload.readBigUInt64BE(9) !== 0n
      )
        throw Error("invalid order decision");
      intent.result = code;
      if (code) {
        const rejection = { ...msg, browserId: intent.browserId };
        this.history.push(rejection);
        emit(rejection);
      }
      return;
    }
    if (
      f.type !== Type.Execution ||
      this.current !== undefined ||
      this.confirming !== undefined ||
      intent.result
    )
      throw Error("unexpected report");
    const sequence = f.payload.readBigUInt64BE();
    if (sequence === 0n || sequence < this.sequence)
      throw Error("invalid sequence");
    this.current = sequence;
    if (sequence === this.sequence) {
      if (
        this.lastReport?.requestId !== f.requestId ||
        !this.lastReport.payload.equals(f.payload)
      )
        throw Error("changed report");
      if (this.received === sequence) {
        this.ack(sequence, send);
        return;
      }
    } else {
      this.lastReport = f;
      this.sequence = sequence;
      this.history.push({ ...msg, browserId: intent.browserId });
    }
    emit({ ...msg, browserId: intent.browserId });
  }
  ack(sequence: bigint, send: (data: Buffer) => void) {
    if (!sequence || sequence !== this.current)
      throw Error("unexpected browser receipt");
    this.received = sequence;
    this.current = undefined;
    this.confirming = sequence;
    const body = Buffer.alloc(8);
    body.writeBigUInt64BE(sequence);
    send(frame(Type.ReportAck, sequence, body, 4));
  }
  busy() {
    return (
      this.resultWait.size > 0 ||
      this.current !== undefined ||
      this.confirming !== undefined
    );
  }
}
