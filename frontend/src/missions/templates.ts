// Beginnings for a mission of one's own: which building blocks (core/src/mission_blocks.cpp) one after the other, and a
// first name and description

const L = (key: string) => key;  // marks a catalog key for the check in i18n.test.ts
export interface MissionTemplate {
  id: string;
  label: string;  // catalog keys
  help: string;
  description: string;
  steps: { block: string; values?: Record<string, string> }[];
}
export const templates: MissionTemplate[] = [
  { id: "delivery", label: L("Delivery"), help: L("Bring wares to a station."), description: L("We are running short of wares. Whoever brings us what we need will be paid well."),
    steps: [{ block: "deliver", values: { amount: "100" } }] },
  { id: "bounty", label: L("Bounty"), help: L("Find one ship and destroy it."), description: L("A ship has caused us trouble for too long. Find it and make sure that it ends."),
    steps: [{ block: "destroy", values: { amount: "1" } }] },
  { id: "escort", label: L("Escort"), help: L("Bring a ship safely to its destination."), description: L("One of our ships has to go through dangerous space. Stay with it until it has arrived."),
    steps: [{ block: "escort", values: { amount: "4" } }] },
  { id: "clear", label: L("Clear a sector"), help: L("Fly to a sector and destroy a group of ships there."), description: L("Hostile ships have settled in one of our sectors. Drive them out."),
    steps: [{ block: "visit" }, { block: "destroy", values: { amount: "5" } }] },
  { id: "scout", label: L("Reconnaissance"), help: L("Visit three sectors one after the other."), description: L("We need to know what is going on out there. Fly to these sectors and have a look around."),
    steps: [{ block: "visit" }, { block: "visit" }, { block: "visit" }] },
  { id: "messenger", label: L("Messenger"), help: L("Talk to one station manager, then take the answer to another."), description: L("This message is not meant for the open channels. Take it there in person."),
    steps: [{ block: "talk" }, { block: "talk" }] },
  { id: "story", label: L("Short story"), help: L("A talk, a delivery, a fight and a report at the end."), description: L("Something is not right here. Speak to our contact, everything else will follow."),
    steps: [{ block: "talk" }, { block: "deliver", values: { amount: "50" } }, { block: "destroy", values: { amount: "3" } }, { block: "talk" }] },
];
