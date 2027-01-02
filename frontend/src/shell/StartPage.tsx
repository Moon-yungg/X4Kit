// The start page: a mod to work in, and what one can change, in the player's words
import { useState } from "react";
import { fail } from "./documents";
import { Contact } from "./Contact";
import { UpdateCard } from "./updates";
import { gameState, useGame } from "../game";
import { t } from "../i18n";
import { Glyph, glyph } from "../icons";
import { pickFolder } from "../project";
import { changeSettings, useSettings } from "../settings";
import { Banner, Button, Spinner } from "../ui";
import { NotLoadedNote } from "./NotLoadedNote";
import { newMod, openMod, OpeningNote, useOpening } from "./ModDialogs";
import { openDocument, setWorkbench } from "./workbench";

// no X4 on this computer that X4Kit could find: nothing works without it, so it is asked for right here
function FindGame() {
  const [busy, setBusy] = useState(false);
  const [wrong, setWrong] = useState("");
  const use = (folder: string | null) => {
    setBusy(true);
    setWrong("");
    changeSettings({ gameFolder: folder }).then((refused) => {
      if (refused) setWrong(t("There is no X4 in %1.", folder ?? ""));
      else if (!folder && gameState().noGame) setWrong(t("Still not found."));
    }).catch(fail).finally(() => setBusy(false));
  };
  return (
    <div className="start-update" data-find-game>
      <span className="start-update-title">{t("Where is X4?")}</span>
      <span className="settings-hint">{t("X4Kit looked in Steam, GOG and the usual folders and did not find the game. Show it the folder \u201CX4 Foundations\u201D. In Steam: right-click X4, Manage, Browse local files.")}</span>
      {wrong && <Banner severity="danger">{wrong}</Banner>}
      <span className="settings-row">
        <Button variant="primary" icon={Glyph.Folder} disabled={busy} onClick={() => void pickFolder(t("Choose the folder \u201CX4 Foundations\u201D")).then((f) => f && use(f), fail)}>{t("Choose the folder\u2026")}</Button>
        <Button icon={Glyph.Search} disabled={busy} onClick={() => use(null)}>{t("Look again")}</Button>
        {busy && <Spinner />}
      </span>
    </div>
  );
}

export function StartPage() {
  const game = useGame();
  const opening = useOpening();
  const settings = useSettings(game.project?.folder);
  const recent = settings?.recentProjects ?? [];
  const area = (id: string) => () => setWorkbench({ area: id, navigator: true });
  const topics = [
    { glyph: Glyph.Ship, title: t("Ships and equipment"), text: t("Hull, crew, flight, weapons, shields and engines"), run: area("ships") },
    { glyph: Glyph.Import, title: t("Your own ship"), text: t("Bring in a 3D model of your own as a new ship"), run: () => openDocument("newship:new") },
    { glyph: Glyph.Import, title: t("Your own weapon"), text: t("Bring in a 3D model of your own as a new weapon or turret"), run: () => openDocument("newweapon:new") },
    { glyph: Glyph.Import, title: t("Your own cockpit, bridge or room"), text: t("Bring in a 3D model of your own as a bridge, a cockpit or a room"), run: () => openDocument("newcockpit:new") },
    { glyph: Glyph.Factory, title: t("Stations"), text: t("Modules, construction cost and what the factions build"), run: area("stations") },
    { glyph: Glyph.Import, title: t("Your own station module"), text: t("Bring in a 3D model of your own as a new module"), run: () => openDocument("newmodule:new") },
    { glyph: Glyph.Money, title: t("Wares and prices"), text: t("Prices, recipes, storage and who sells what"), run: area("economy") },
    { glyph: Glyph.Planet, title: t("Universe"), text: t("The galaxy map, sectors, sunlight and resources"), run: () => { area("universe")(); openDocument("map"); } },
    { glyph: Glyph.Flag, title: t("Factions and diplomacy"), text: t("Names, relations, licences and races"), run: area("factions") },
    { glyph: Glyph.Timer, title: t("Jobs"), text: t("How many ships each faction sends out, which ones and what they do"), run: area("jobs") },
    { glyph: Glyph.People, title: t("NPCs"), text: t("Look at the game's people, and bring in 3D NPCs of your own"), run: area("characters") },
    { glyph: Glyph.Quest, title: t("Missions"), text: t("Names, texts, rewards, difficulty and waiting times, step by step"), run: area("missions") },
    { glyph: Glyph.Play, title: t("Game starts and rules"), text: t("Who the player is, with which ship and money, and where it begins"), run: area("gamestarts") },
    { glyph: Glyph.Code, title: t("Scripts"), text: t("What happens in the game: triggers and actions, about everything there is"), run: area("scripts") },
    { glyph: Glyph.Translate, title: t("Game texts"), text: t("Find any text of the game in every language"), run: () => openDocument("texts") },
  ];
  return (
    <div className="start">
      <div className="start-inner">
        <h1>{game.project ? t("Mod: %1", game.project.name || game.project.id) : t("What do you want to change in X4?")}</h1>
        <p className="start-lead">{t("Pick something, edit it like a form, save. X4Kit writes the mod files for you.")}</p>
        {game.state === "error" && game.noGame && <FindGame />}
        <NotLoadedNote />
        <UpdateCard settings={settings} />
        <Contact />
        <div className="start-topics">
          {topics.map((x) => (
            <button key={x.title} type="button" className="start-card" onClick={x.run}>
              <span className="ui-glyph start-glyph" aria-hidden="true">{glyph(x.glyph)}</span>
              <span className="start-title">{x.title}</span>
              <span className="start-text">{x.text}</span>
            </button>
          ))}
        </div>
        {opening ? (
          <div className="start-mod"><OpeningNote folder={opening} /></div>
        ) : (
          <div className="start-mod">
            <Button variant="primary" icon={Glyph.Add} onClick={() => void newMod()}>{t("New mod")}</Button>
            <Button icon={Glyph.Folder} onClick={() => void openMod().catch(fail)}>{t("Open mod")}</Button>
          </div>
        )}
        {recent.length > 0 && !opening && (
          <div className="start-recent">
            <div className="section-title">{t("Recent mods")}</div>
            {recent.filter((r) => r !== game.project?.folder).map((r) => (
              <button key={r} type="button" className="start-recent-row" title={r} onClick={() => void openMod(r).catch(fail)}>
                <span className="ui-glyph" aria-hidden="true">{glyph(Glyph.Project)}</span>
                <span>{r.replace(/\\/g, "/").split("/").pop()}</span>
                <span className="start-recent-path">{r}</span>
              </button>
            ))}
          </div>
        )}
      </div>
    </div>
  );
}
