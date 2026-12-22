// A failure while drawing stays where it happened: a tab shows it, the rest of X4Kit goes on (without it React empties
// the whole window). A part of the page that cannot be loaded any more (X4Kit was built anew while it ran) asks for a
// reload instead of an error.
import { Component, type ReactNode } from "react";
import { t } from "../i18n";
import { ErrorState } from "./EmptyState";

const isStale = (e: Error) => /dynamically imported module|Importing a module script failed|Failed to fetch/i.test(e.message);

export class Boundary extends Component<{ children: ReactNode; className?: string }, { error: Error | null }> {
  state = { error: null as Error | null };
  static getDerivedStateFromError(error: Error) {
    return { error };
  }
  render() {
    const e = this.state.error;
    if (!e) return this.props.children;
    return isStale(e)
      ? <ErrorState className={this.props.className} title={t("X4Kit was updated while it ran")} error={t("Reload the window to go on; nothing you saved is lost.")} onRetry={() => location.reload()} />
      : <ErrorState className={this.props.className} title={t("This could not be shown")} error={e.message} onRetry={() => this.setState({ error: null })} />;
  }
}
