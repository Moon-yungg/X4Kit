// the UI kit's view of the host messages (the page's own module is ../bridge.ts)
import { command, inHost, on, post, request } from "../bridge";

export { on, request };
export const hasHost = inHost;
// one-way messages of the kit (the theme tells the host its colours); commands go through ../bridge.ts command()
export function send(message: Record<string, unknown>): void {
  if (message.type === "command") command(String(message.name));
  else post(message);
}
