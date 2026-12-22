import { createRoot } from "react-dom/client";
import { App } from "./App";
import { Boundary } from "./ui/Boundary";
import { loadLanguage, pickLanguage } from "./i18n";
import { applyDensity } from "./density";
import { applyTheme, loadSystemAccent } from "./theme";
import "dockview-react/dist/styles/dockview.css";
import "./ui/tokens.css";
import "./ui/ui.css";
import "./styles.css";
import "./shell/shell.css";
import "./entities/entities.css";

applyTheme();
loadSystemAccent();
applyDensity();
loadLanguage(pickLanguage())
  .catch(() => {})
  .finally(() => createRoot(document.getElementById("root")!).render(<Boundary><App /></Boundary>));
