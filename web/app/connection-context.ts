import { createContext, useContext } from "react";
export const Connection = createContext({
  pendingKey: "chronos.pending.v1",
  async connectSocket(path: string) {
    if (location.protocol === "https:")
      throw Error("Authenticated connection required");
    const url = new URL(
      process.env.NEXT_PUBLIC_ADAPTER_URL ?? "ws://127.0.0.1:8090/ws",
    );
    url.pathname = path;
    return new WebSocket(url);
  },
});
export const useConnection = () => useContext(Connection);
