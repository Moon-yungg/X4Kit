// Settings as one tab of cards (Ctrl+comma, the gear of the activity bar), as CDKit's: every change applies at once and
// is kept. The look is the page's own (view state), folders and defaults are the host's (settings.ts).
import { useState, type ReactNode } from "react";
import { useDensity, type Density } from "../density";
import { useGame, type Installed } from "../game";
import { gameLanguageSetting, languageList, languageSetting, setGameLanguage, setLanguage, t, useLanguage, type LanguageSetting } from "../i18n";
import { Glyph } from "../icons";
import { pickFolder } from "../project";
import { changeSettings, useSettings, type Place, type Refused, type SettingValues } from "../settings";
import { setAccentColor, setThemeMode, useTheme, type ThemeMode } from "../theme";
import { AccentColorField, Banner, Button, EntityLink, Field, IconButton, SearchField, Section, SelectField, Skeleton, Spinner, Switch, TextField, toast } from "../ui";
import { allCommands, shortcutText } from "./commands";
import { fail } from "./documents";
import { openMod } from "./ModDialogs";
import { UpdateSection } from "./updates";


function refusal(what: Refused): string {
  if (what === "game") return t("This is not the X4 folder: it holds neither 01.cat nor version.dat. Choose the folder \u201CX4 Foundations\u201D, where the game itself is.");
  if (what === "user") return t("This is not your X4 folder: it holds no config.xml. It is the folder with a number as its name in Documents\\Egosoft\\X4.");
  if (what === "blender") return t("There is no Blender in this folder.");
  return t("This folder does not exist.");
}

// a folder with where it comes from, a way to choose another and one back to the found one
// a text to be copied into another program's settings
function CopyRow({ label, text }: { label: string; text: string }) {
  return (
    <Row label={label}>
      <span className="settings-copy">
        <code>{text}</code>
        <IconButton icon={Glyph.Copy} label={t("Copy")} onClick={() => void navigator.clipboard.writeText(text).then(() => toast(t("Copied"), { severity: "success" }))} />
      </span>
    </Row>
  );
}

function Folder({ label, hint, place, option, setting, title, busy, onSet }: {
  label: string;
  hint: string;
  place: Place;
  option?: string;  // the command line's, which wins
  setting: "gameFolder" | "userFolder" | "blenderFolder";
  title: string;
  busy: boolean;
  onSet: (values: SettingValues) => Promise<Refused | null>;
}) {
  const [error, setError] = useState("");
  const fixed = place.by === "commandLine";
  const set = (folder: string | null) => {
    setError("");
    onSet({ [setting]: folder }).then((refused) => refused && setError(`${folder}: ${refusal(refused)}`), (e: Error) => setError(e.message));
  };
  const from = fixed ? t("Given by %1 on the command line, which goes before the setting.", option ?? "") : place.by === "setting" ? t("Chosen by you.") : place.by === "found" ? t("Found automatically.") : t("Not found.");
  return (
    <Field label={label} hint={`${from} ${hint}`} error={error || undefined}>
      <span className="settings-row" data-setting={setting}>
        <span className="settings-folder">{place.folder || "\u2013"}</span>
        <Button icon={Glyph.Folder} disabled={fixed || busy} onClick={() => void pickFolder(title).then((f) => f && set(f), fail)}>{t("Choose\u2026")}</Button>
        <Button icon={Glyph.Search} disabled={fixed || busy || place.by !== "setting"} onClick={() => set(null)}>{t("Find again")}</Button>
      </span>
    </Field>
  );
}

const byName = (a: Installed, b: Installed) => (a.name || a.id).localeCompare(b.name || b.id);

function leftWhy({ why, detail = "" }: NonNullable<Installed["left"]>): string {
  if (why === "missing") return t("needs %1, which is not installed", detail);
  if (why === "off") return t("needs %1, which is not loaded either", detail);
  if (why === "ring") return t("its dependencies go round in a circle");
  if (why === "double") return t("the same extension is there twice");
  if (why === "reserved") return t("names beginning with ego_ belong to Egosoft's own extensions");
  return t("its files cannot be read");
}

// the extensions X4Kit reads, in the order the game loads them: on or off for X4Kit alone; the game keeps the choice in its
// own menu. What is not loaded has no place in that order and stands below by name, with the reason when it is switched on
function Extensions({ own, busy, onSet }: { own: Record<string, boolean>; busy: boolean; onSet: (values: SettingValues) => Promise<Refused | null> }) {
  const game = useGame();
  const [query, setQuery] = useState("");
  const all = game.installed ?? [];
  if (!all.length) return null;
  const order = new Map((game.extensions ?? []).map((e, i) => [e.id, i + 1]));
  const words = query.toLowerCase().split(/\s+/).filter(Boolean);
  const found = all.filter((e) => words.every((w) => `${e.name} ${e.id} ${e.dir}`.toLowerCase().includes(w)));
  const loaded = found.filter((e) => e.on).sort((a, b) => order.get(a.id)! - order.get(b.id)!);
  const rest = found.filter((e) => !e.on).sort((a, b) => Number(!!b.left) - Number(!!a.left) || byName(a, b));
  const set = (id: string, on: boolean, inGame: boolean) => {
    const next = { ...own };
    if (on === inGame) delete next[id];  // as the game again: nothing of X4Kit's own to keep
    else next[id] = on;
    void onSet({ extensions: Object.keys(next).length ? next : null }).catch(fail);
  };
  const row = (e: Installed) => {
    const stuck = e.left?.why === "double" || e.left?.why === "reserved";  // no switch helps
    const where = e.project ? t("Your open mod") : e.workshop ? t("Steam Workshop") : e.egosoft ? t("DLC") : t("Extensions folder");
    const wanted = e.project || e.on || (!!e.left && !stuck);
    return (
      <div key={e.folder} className="settings-extension" data-extension={e.id}>
        <span className="settings-extension-place">{e.on && order.get(e.id)}</span>
        <Switch label={e.name || e.id} checked={wanted} disabled={busy || e.project || stuck} onChange={(on) => set(e.id, on, e.game)} />
        <span className="settings-extension-facts" title={[e.left?.why === "unreadable" && e.left.detail, e.description, e.folder].filter(Boolean).join("\n")}>
          {e.left && <><span className="settings-extension-left">{leftWhy(e.left)}</span> · </>}
          {where} · {e.dir} · {e.game ? t("on in the game") : t("off in the game")}{e.id in own && ` · ${t("switched here")}`}
        </span>
      </div>
    );
  };
  return (
    <Section title={t("Extensions")} hint={t("Only for X4Kit: what you switch here changes nothing in the game. An extension you leave as it is follows your choice in the game.")}>
      {all.length > 10 && <SearchField value={query} onChange={setQuery} placeholder={t("Search %1", t("Extensions"))} />}
      {!found.length && <p className="settings-hint">{t("Nothing found")}</p>}
      {loaded.length > 0 && (
        <>
          <p className="settings-extension-group">{t("In the order they load")}</p>
          <p className="settings-hint">{t("The game goes by the names of the folders, and by what an extension needs. Where two change the same, the one further down wins.")}</p>
          {loaded.map(row)}
        </>
      )}
      {rest.length > 0 && <p className="settings-extension-group">{t("Not loaded")}</p>}
      {rest.map(row)}
    </Section>
  );
}

const Row = ({ label, hint, children }: { label: string; hint?: string; children: ReactNode }) => <Field label={label} hint={hint}>{children}</Field>;

export function SettingsPage() {
  useLanguage();
  const game = useGame();
  const theme = useTheme();
  const [density, setDensity] = useDensity();
  const settings = useSettings(game.project?.folder);
  const [busy, setBusy] = useState(false);
  const [folderError, setFolderError] = useState("");
  const set = (values: SettingValues) => {
    setBusy(true);
    return changeSettings(values).finally(() => setBusy(false));
  };
  const setModFolder = (folder: string | null) => {
    setFolderError("");
    set({ modFolder: folder }).then((refused) => refused && setFolderError(`${folder}: ${refusal(refused)}`), (e: Error) => setFolderError(e.message));
  };
  const recent = settings?.recentProjects ?? [];
  const keys = allCommands().filter((c) => c.shortcut);
  return (
    <div className="start settings">
      <div className="start-inner">
        <h1>{t("Settings")}</h1>
        <p className="start-lead">{t("Every change applies at once.")}</p>
        <Section title={t("Language and appearance")}>
          <Row label={t("X4Kit's language")}>
            <SelectField ariaLabel={t("X4Kit's language")} value={languageSetting()} onChange={(v) => void setLanguage(v as LanguageSetting).catch(fail)}
              options={[{ value: "system", label: t("Like the system") }, ...languageList.map((l) => ({ value: l.id, label: l.name }))]} />
          </Row>
          <Row label={t("Language of the game's texts")} hint={t("For ships, wares, sectors and everything else from X4. Names and descriptions you write go into your mod in this language.")}>
            <SelectField ariaLabel={t("Language of the game's texts")} value={String(gameLanguageSetting())} onChange={(v) => setGameLanguage(v === "page" ? "page" : Number(v))}
              options={[{ value: "page", label: t("Like X4Kit") }, ...languageList.map((l) => ({ value: String(l.game), label: l.name }))]} />
          </Row>
          <Row label={t("Colours")}>
            <SelectField ariaLabel={t("Colours")} value={theme.mode} onChange={(v) => setThemeMode(v as ThemeMode)}
              options={[{ value: "system", label: t("Like the system") }, { value: "dark", label: t("Dark") }, { value: "light", label: t("Light") }]} />
          </Row>
          <Row label={t("Accent colour")}><AccentColorField ariaLabel={t("Accent colour")} onChange={setAccentColor} /></Row>
          <Row label={t("Density")}>
            <SelectField ariaLabel={t("Density")} value={density} onChange={(v) => setDensity(v as Density)}
              options={[{ value: "compact", label: t("Compact: more on the screen") }, { value: "comfortable", label: t("Comfortable: more room") }]} />
          </Row>
        </Section>
        {!settings ? <Skeleton /> : (
          <>
            <Section title={t("Game")} actions={busy && <span className="settings-busy"><Spinner />{t("Reading the game")}</span>}>
              {game.state === "error" && !busy && <Banner severity="danger">{game.noGame ? t("X4 was not found.") : game.error}</Banner>}
              <Folder label={t("X4 folder")} hint={t("X4Kit only reads it.")} place={settings.game} option="--game" setting="gameFolder" title={t("Choose the folder \u201CX4 Foundations\u201D")} busy={busy} onSet={set} />
              <Folder label={t("Your X4 data")} hint={t("Says which extensions you switched on in the game.")} place={settings.user} setting="userFolder" title={t("Choose your folder in Documents\\Egosoft\\X4")} busy={busy} onSet={set} />
              <Row label={t("Steam Workshop")}>
                <Switch label={t("Include the mods you subscribed to")} checked={settings.workshop} disabled={busy} onChange={(on) => void set({ workshop: on }).catch(fail)} />
              </Row>
            </Section>
            <Extensions own={settings.extensions ?? {}} busy={busy} onSet={set} />
            <Section title={t("3D program")}>
              <Folder label="Blender" hint={t("For \u201COpen in Blender\u201D on the import pages.")} place={settings.blender} setting="blenderFolder" title={t("Choose the folder of Blender")} busy={busy} onSet={set} />
            </Section>
            <Section title={t("AI programs")} hint={t("X4Kit is an MCP server: Claude, Cursor and others can read the game and work in your mod with it.")}>
              <Row label={t("This window")}>
                <Switch label={t("AI programs may work in this window")} checked={settings.mcp} disabled={busy} onChange={(on) => void set({ mcp: on }).catch(fail)} />
              </Row>
              <p className="settings-hint">{t("You see each change here at once. Switched off, they work without the window, in a mod folder you name to them.")}</p>
              <CopyRow label="Claude Code" text={`claude mcp add x4kit -- "${settings.cli}" mcp`} />
              <CopyRow label={t("Other programs")} text={`{ "mcpServers": { "x4kit": {\n  "command": ${JSON.stringify(settings.cli)},\n  "args": ["mcp"]\n} } }`} />
            </Section>
            <UpdateSection settings={settings} busy={busy} />
            <Section title={t("New mods")} hint={t("Filled in when you make a new mod.")}>
              <Row label={t("Author")}>
                <TextField ariaLabel={t("Author")} value={settings.author ?? ""} onCommit={(v) => void set({ author: v.trim() || null }).catch(fail)} />
              </Row>
              <Field label={t("Save in")} error={folderError || undefined}>
                <span className="settings-row" data-setting="modFolder">
                  <span className="settings-folder">{settings.modFolder || t("Ask every time")}</span>
                  <Button icon={Glyph.Folder} disabled={busy} onClick={() => void pickFolder(t("Where should new mods be kept?")).then((f) => f && setModFolder(f), fail)}>{t("Choose\u2026")}</Button>
                  <Button disabled={busy || !settings.modFolder} onClick={() => setModFolder(null)}>{t("Ask every time")}</Button>
                </span>
              </Field>
            </Section>
            <Section title={t("Recent mods")} actions={<Button icon={Glyph.Delete} disabled={busy || !recent.length} onClick={() => void set({ recentProjects: null }).catch(fail)}>{t("Clear list")}</Button>}
              hint={recent.length ? t("Clearing the list deletes no mod.") : t("No mods opened yet.")}>
              {recent.map((r) => <div key={r} className="settings-recent"><EntityLink onClick={() => void openMod(r)}>{r}</EntityLink></div>)}
            </Section>
          </>
        )}
        <Section title={t("Keyboard shortcuts")}>
          <dl className="settings-keys">
            {keys.map((c) => <div key={c.id}><dt>{t(c.label)}</dt><dd><kbd>{shortcutText(c.shortcut!)}</kbd></dd></div>)}
          </dl>
        </Section>
      </div>
    </div>
  );
}
