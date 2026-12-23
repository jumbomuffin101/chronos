import { createRoot } from "react-dom/client";
import { useState } from "react";
import PaperTerminal from "./paper-terminal";
import { Connection } from "./connection-context";

const root = createRoot(document.getElementById("root")!);
async function start() {
  const response = await fetch("/session");
  if (!response.ok) throw Error();
  const { name, csrf, cache } = await response.json();
  const pendingKey = "chronos.pending." + cache;
  for (const key of Object.keys(sessionStorage))
    if (key.startsWith("chronos.pending.") && key !== pendingKey)
      sessionStorage.removeItem(key);
  async function post(path: string, data: object) {
    const res = await fetch(path, {
      method: "POST",
      headers: { "Content-Type": "application/json", "X-CSRF": csrf },
      body: JSON.stringify(data),
    });
    if (!res.ok) {
      if (name && res.status === 403) {
        sessionStorage.removeItem(pendingKey);
        location.reload();
      }
      throw Error();
    }
    return res.json();
  }
  function Entry() {
    const [signup, setSignup] = useState(false),
      [message, setMessage] = useState(""),
      [busy, setBusy] = useState(false);
    return (
      <form
        className="auth-card"
        onSubmit={async (e) => {
          e.preventDefault();
          const fields = Object.fromEntries(new FormData(e.currentTarget));
          setBusy(true);
          try {
            await post(signup ? "/signup" : "/login", fields);
            location.replace("/");
          } catch {
            setMessage(
              "Unable to sign in. Check your details or try again later.",
            );
            setBusy(false);
          }
        }}
      >
        <small>CHRONOS · LOCAL PAPER TRADING</small>
        <h1>{signup ? "Create your account" : "Welcome back"}</h1>
        <label>
          Username
          <input
            autoComplete="username"
            name="username"
            required
            pattern="[a-zA-Z0-9_]{3,32}"
          />
        </label>
        <label>
          Password
          <input
            type="password"
            name="password"
            minLength={15}
            required
            autoComplete={signup ? "new-password" : "current-password"}
          />
        </label>
        {signup && (
          <>
            <small>
              Use 3–32 letters, digits or underscores for your username and at
              least 15 characters for your password.
            </small>
            <label>
              Invitation code
              <input
                type="password"
                name="invitation"
                autoComplete="off"
                required
              />
            </label>
          </>
        )}
        <button className="execute" disabled={busy}>
          {signup ? "Create account" : "Sign in"}
        </button>
        <button
          type="button"
          disabled={busy}
          onClick={() => {
            setSignup(!signup);
            setMessage("");
          }}
        >
          {signup ? "Back to sign in" : "Use an invitation"}
        </button>
        <div role="status">{message}</div>
      </form>
    );
  }
  if (!name) {
    root.render(<Entry />);
    return;
  }
  const connection = {
    pendingKey,
    async connectSocket(path: string) {
      const { ticket } = await post("/ticket", { path });
      return new WebSocket("wss://" + location.host + path, [
        "chronos",
        ticket,
      ]);
    },
  };
  const channel = new BroadcastChannel("chronos-auth");
  channel.onmessage = () => {
    sessionStorage.removeItem(pendingKey);
    location.reload();
  };
  async function logout() {
    try {
      await post("/logout", {});
      sessionStorage.removeItem(pendingKey);
      channel.postMessage("logout");
      location.replace("/");
    } catch {
      root.render(
        <p role="alert">
          Logout unconfirmed. Close all tabs and retry when connected.
        </p>,
      );
    }
  }
  root.render(
    <main className="terminal">
      <nav className="mast">
        <strong className="word">Chronos</strong>
        <span>
          Paper Trading · <span className="identity-name">{name}</span>
        </span>
        <button onClick={logout}>Sign out</button>
      </nav>
      <Connection.Provider value={connection}>
        <PaperTerminal />
      </Connection.Provider>
    </main>,
  );
}
window.addEventListener("pageshow", (e) => {
  if (e.persisted) location.reload();
});
start().catch(() =>
  root.render(<p role="alert">Local session unavailable. Reload to retry.</p>),
);
