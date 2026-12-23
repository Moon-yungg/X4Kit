// A group's heading in a list folds it: with a click, and by keyboard with Enter, Space or the arrows to the side.
import type { KeyboardEvent } from "react";

export const groupHeading = (open: boolean, toggle: () => void) => ({
  role: "button",
  tabIndex: 0,
  "aria-expanded": open,
  onClick: toggle,
  onKeyDown: (e: KeyboardEvent) => {
    if (e.key !== "Enter" && e.key !== " " && e.key !== (open ? "ArrowLeft" : "ArrowRight")) return;
    e.preventDefault();
    e.stopPropagation();  // the list opens its chosen row on Enter
    toggle();
  },
});
