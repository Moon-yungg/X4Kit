(() => {
  // X4Kit's homepage: built on the CDKit page's interactions (nav, reveal, card spotlight, showcase, lightbox, counters,
  // latest release), with a starfield in the hero and English/German switched in place.
  const REPO = 'Moon-yungg/X4Kit-Releases';
  const reduced = matchMedia('(prefers-reduced-motion: reduce)').matches;

  /* ---------- texts ---------- */
  const de = {
    'nav.features': 'Funktionen', 'nav.showcase': 'Einblicke', 'nav.how': "So geht's", 'nav.faq': 'Fragen', 'nav.download': 'Download',
    'hero.free': 'KOSTENLOS', 'hero.badge': 'Das Modding-Werkzeug für X4: Foundations',
    'hero.title': 'Bau dir das X4, <span class="grad-text">das du immer wolltest</span>',
    'hero.lead': 'Waren, Schiffe, Stationen, Forschung, Jobs, NPCs, Missionen und Skripte in Formularen und in 3D ändern – ohne XML von Hand. X4Kit schreibt die kleinstmöglichen Diff-Patches in deine Erweiterung, prüft jeden gegen das Spiel und baut die Kataloge.',
    'hero.download': 'Für Windows herunterladen', 'hero.tour': 'In Aktion sehen',
    'hero.portable': 'X4: Foundations 8.00 und 9.00', 'hero.readonly': 'Spielordner bleibt unberührt',
    'stats.files': 'Spieldateien geändert – alles landet in deiner Mod', 'stats.kinds': 'Arten von Spieldaten als Formulare',
    'stats.langs': 'Spielsprachen, direkt übersetzt', 'stats.dlc': 'DLC-Patches in 3 Sekunden neu geprüft',
    'features.eyebrow': 'Alles an einem Ort', 'features.title': 'Ein Werkzeug. <span class="grad-text">Das ganze Universum.</span>',
    'features.lead': 'Vom einzelnen geänderten Preis bis zu neuen Clustern, eigenen Schiffen und NPCs mit deinem eigenen Gesicht – X4Kit begleitet dich von der Idee bis zur installierten Erweiterung.',
    'f.forms.title': 'Formulare statt XML',
    'f.forms.text': 'Jede Ware, jedes Schiff, jede Waffe, jeder Schild, jedes Triebwerk, Stationsmodul, jede Fraktion, jeder Job und Spielstart ist eine Seite mit lesbaren Feldern. Der Wert des Spiels steht neben deinem, ein Klick holt ihn zurück; eine Vergleichstabelle ändert eine ganze Art auf einmal.',
    'f.ships.title': 'Schiffe in 3D', 'f.ships.text': 'Jedes Schiff und Modul mit Materialien, Lackierung und Lichtern des Spiels. Plätze mit Triebwerken, Waffen, Türmen und Schilden füllen und sofort sehen.',
    'f.import.title': 'Eigene 3D-Modelle', 'f.import.text': 'Schiffe, Stationsmodule, Waffen und Geschütze aus GLB, glTF, FBX oder OBJ. X4Kit macht daraus die Modelldateien des Spiels, Kollision, Plätze und die Ware.',
    'f.stations.title': 'Ganze Stationen', 'f.stations.text': 'Baupläne als die Station, die sie bauen, jedes Modul an seinem Platz. Module, Baukosten und die Stationen jeder Fraktion als Formulare.',
    'f.map.title': 'Die Galaxie als Karte', 'f.map.text': 'Cluster auf ihrem Hexraster, gefärbt nach Besitzer, Sonnenlicht, Wirtschaft oder Rohstoffen. Cluster, Sektoren, Tore und Rohstoffregionen hinzufügen.',
    'f.jobs.title': 'Jobs', 'f.jobs.text': 'Wie viele Schiffe jede Fraktion fliegen lässt, welche und was sie tun – mit den Schiffen, die jeder Job schicken kann, und ihrem Anteil.',
    'f.npcs.title': 'NPCs und dein eigenes Gesicht', 'f.npcs.text': '3D-Figuren importieren, NPCs neu einkleiden und Mimik und Lippenbewegung mit der Webcam aufnehmen. Die Bilder verlassen deinen PC nie.',
    'f.anim.title': 'Animationen', 'f.anim.text': 'Körperanimationen aus Mixamo und anderen als GLB, glTF oder FBX, auf die Skelette des Spiels übertragen und im Bewegungsformat des Spiels geschrieben.',
    'f.texts.title': 'Jede Sprache', 'f.texts.text': 'Jeder Name und jede Beschreibung klappt in alle Sprachen des Spiels auf. Ändere eine; die anderen behalten ihren Wortlaut.',
    'f.scripts.title': 'Skripte', 'f.scripts.text': 'Was im Spiel passiert: Auslöser, Bedingungen und Aktionen als lesbare Schritte oder als Quelltext. Jedes Skript verlinkt die Schiffe, Waren und Fraktionen, die es nennt, und jede davon zeigt, welche Skripte sie verwenden.',
    'f.research.title': 'Forschung', 'f.research.text': 'Das ganze Forschungsmenü als Baum: was setzt was voraus. Zieh eine Linie, um eine Forschung zur Voraussetzung einer anderen zu machen, und lege eigene mit Dauer und Kosten an.',
    'f.ui.title': 'Die Oberfläche des Spiels', 'f.ui.text': 'Farben einzelner Stellen, eigene Bilder und eigene Menüs mit Werten und Knöpfen, dargestellt wie im Spiel.',
    'f.ai.title': 'Arbeitet mit KI-Assistenten', 'f.ai.text': 'X4Kit ist ein MCP-Server: Claude, Cursor und andere können im Spiel nachschlagen und deine Mod mit den Werkzeugen von X4Kit ändern. Du siehst im Fenster dabei zu.',
    'f.missions.title': 'Missionen', 'f.missions.text': 'Die Missionen des Spiels als lesbarer Ablauf, dessen Schritte du hinzufügen, ändern und entfernen kannst – und neue aus Bausteinen: liefern, begleiten, zerstören, sprechen, belohnen.',
    'f.changes.title': 'Alle Änderungen im Blick', 'f.changes.text': 'Deine Mod als Liste: geändert, neu, entfernt – mit dem Wert des Spiels neben deinem. Nimm einzelne Änderungen zurück, oder nimm Dinge aus dem Spiel und hol sie später wieder.',
    'f.packed.title': 'Mods anderer', 'f.packed.text': 'Gepackte Mods öffnen, zum Bearbeiten entpacken und ihre Patches ergänzen statt neu schreiben – Kommentare und Ordnung des Autors bleiben.',
    'f.cli.title': 'Spieldateien und Kommandozeile', 'f.cli.text': 'Jede Datei des Spiels und seiner DLCs, zusammengeführt wie das Spiel sie sieht. Und alles, was der Editor kann, gibt es zuerst in x4kit-cli.',
    'show.eyebrow': 'Ein Blick hinein', 'show.title': 'Gemacht für Modder, <span class="grad-text">nicht für Dateiformate</span>',
    'show.lead': 'Keine Kataloge von Hand entpacken, kein XPath. X4Kit spricht die Formate des Spiels, damit du an deine Mod denken kannst.',
    'how.eyebrow': "So geht's", 'how.title': 'Von der Idee ins Spiel <span class="grad-text">in drei Schritten</span>',
    'how.lead': 'Eine Mod ist ein Ordner in Quellform. X4Kit liest das Spiel mit ihr, schreibt hinein, was du änderst, und baut die Erweiterung, die das Spiel lädt.',
    'how.1.title': 'Mod öffnen oder anlegen', 'how.1.text': 'Ordner und Namen wählen oder eine vorhandene Mod öffnen – gepackte werden einmal entpackt. X4Kit öffnet sie beim nächsten Start wieder.',
    'how.2.title': 'Ändern', 'how.2.text': 'Formulare, 3D-Ansichten, die Karte und die Assistenten. Alles lässt sich rückgängig machen, und du siehst genau, was geschrieben wird, bevor es passiert.',
    'how.3.title': 'Bauen und spielen', 'how.3.text': 'Die Prüfseite zeigt, was im Spiel scheitern würde. Bauen macht die Kataloge, Installieren legt die Erweiterung in X4.',
    'safe.eyebrow': 'Sauber gebaut', 'safe.title': 'Patches, mit denen das Spiel <span class="grad-text">einverstanden ist</span>',
    'safe.lead': 'X4Kit schreibt <diff>-Patches, die nur ändern, was du geändert hast, so verortet wie in Egosofts eigenen DLCs. Bevor ein Patch geschrieben wird, wird er noch einmal angewendet: Ist das Ergebnis nicht genau deine Änderung, wird nichts geschrieben.',
    'safe.1.title': 'Gegen das Spiel geprüft', 'safe.1.text': 'Die Patch-Engine folgt dem Spiel, nicht dem RFC – jeder DLC-Patch besteht ihre Prüfung, in etwa drei Sekunden.',
    'safe.2.title': 'Änderungen statt Kopien', 'safe.2.text': 'Deine Erweiterung enthält nur, was abweicht – so läuft sie neben anderen Mods und nach Spiel-Updates weiter.',
    'safe.3.title': 'Verträgt sich mit anderen', 'safe.3.text': 'X4Kit liest die Erweiterungen, die du im Spiel eingeschaltet hast, auch Workshop-Inhalte – und kann jede davon für sich weglassen.',
    'nav.ai': 'KI', 'ai.copy': 'Kopieren', 'ai.code': '# Claude Code verbinden (dein eigener Pfad steht in den Einstellungen von X4Kit)',
    'ai.chat.1': 'Mach Medikamente etwa 20 % teurer.', 'ai.chat.2': 'Durchschnittspreis von 66 auf 80 Cr gesetzt, Minimum 50, Maximum 110. Du siehst es im offenen Fenster; „Meine Mod“ nimmt es zurück.',
    'ai.chat.3': 'Jetzt eine Mission: Energiezellen zu einer Hatikvah-Station bringen, dann den Frachter nach Hause begleiten.',
    'ai.eyebrow': 'Bereit für KI', 'ai.title': 'Lass einen Assistenten <span class="grad-text">die Kleinarbeit machen</span>',
    'ai.lead': 'X4Kit hat einen eingebauten MCP-Server. Assistenten wie Claude oder Cursor schlagen im Spiel nach, bearbeiten Waren, Schiffe, Missionen und Skripte und prüfen deine Mod – in deinem offenen Fenster, wo du jede Änderung siehst, oder für sich allein.',
    'ai.1': 'Zeigt den Patch, bevor er geschrieben wird', 'ai.2': 'Läuft auf deinem PC, ohne einen Netzwerk-Port zu öffnen', 'ai.3': 'Ungespeichertes bleibt deins: Keine andere Mod wird darüber geöffnet', 'ai.4': 'In den Einstellungen mit einem Klick abgeschaltet',
    'ai.how': 'Zum Verbinden: Einstellungen → KI-Programme → die Zeile für deinen Assistenten kopieren.',
    'faq.eyebrow': 'Fragen', 'faq.title': 'Gut zu <span class="grad-text">wissen</span>',
    'faq.1.q': 'Ist X4Kit kostenlos?', 'faq.1.a': 'Ja. Herunterladen, entpacken und X4Kit.exe starten – kein Konto, kein Installer.',
    'faq.2.q': 'Verändert es mein Spiel?', 'faq.2.a': 'Nein. X4Kit liest den Spielordner nur. Deine Arbeit landet im Ordner deiner Mod; erst wenn du auf Installieren drückst, kommt eine gebaute Erweiterung in den extensions-Ordner von X4, und genauso entfernst du sie wieder.',
    'faq.3.q': 'Was brauche ich?', 'faq.3.a': 'Windows 10 oder 11 (64 Bit), X4: Foundations 8.00 und 9.00 und die Microsoft-Edge-WebView2-Laufzeit, die jedes aktuelle Windows hat. Die DLCs sind optional: X4Kit liest die, die du besitzt.',
    'faq.4.q': 'Muss ich XML können?', 'faq.4.a': 'Nein. Du änderst Formulare, die Karte und 3D-Ansichten; X4Kit schreibt das XML. Wenn du willst, zeigt jede Seite genau, was sie schreibt.',
    'faq.5.q': 'Kann ich die Mod eines anderen bearbeiten?', 'faq.5.a': 'Ja, sofern der Autor einverstanden ist. Gepackte Mods werden einmal in einen Arbeitsordner entpackt; X4Kit ergänzt ihre Patches, statt sie neu zu schreiben, so bleiben Kommentare und Ordnung erhalten.',
    'faq.6.q': 'Geht es mit Steam-Workshop-Mods?', 'faq.6.a': 'Ja. X4Kit liest die Workshop-Inhalte und deine Auswahl an Erweiterungen aus dem Spiel, und du kannst jede davon nur für X4Kit abschalten.',
    'faq.8.q': 'Kann mein KI-Assistent es benutzen?', 'faq.8.a': 'Ja. X4Kit spricht das Model Context Protocol; die Einstellungen zeigen die eine Zeile, die es bei Claude Code, Cursor und anderen einträgt. Es arbeitet im offenen Fenster oder ohne, und du kannst das abschalten. Über X4Kit verlässt nichts deinen PC; was dein Assistent an seinen Hersteller schickt, liegt an diesem Assistenten.',
    'faq.7.q': 'Ist es von Egosoft?', 'faq.7.a': 'Nein. X4Kit ist ein Fan-Projekt und gehört nicht zu Egosoft.',
    'cta.title': 'Dein Universum wartet.', 'cta.text': 'X4Kit herunterladen, eine Mod öffnen oder anlegen und in wenigen Minuten die erste Änderung machen.',
    'cta.download': 'X4Kit herunterladen', 'cta.soon': 'Die erste Version ist unterwegs – der Download erscheint hier, sobald sie fertig ist.',
    'foot.releases': 'Versionen',
    'foot.disclaimer': 'X4Kit ist ein kostenloses, von Fans gemachtes Modding-Werkzeug. Es ist nicht mit Egosoft verbunden und wird von Egosoft weder unterstützt noch gesponsert. X4: Foundations und alle zugehörigen Namen und Inhalte sind Marken oder Eigentum ihrer jeweiligen Inhaber; die Bilder zeigen Inhalte des Spiels so, wie X4Kit sie darstellt.',
  };
  const scenes = {
    en: [
      { id: 'ships', label: 'Ships in 3D', img: 'ship', head: 'Every ship, equipped as you like', text: 'The game’s models with their materials, paint and lights. Fill the slots and see the result at once.', list: ['Engines, weapons, turrets and shields per slot', 'Owner paint and paint mods', 'Loadouts and start ships saved from here', 'Your own hulls from GLB, glTF, FBX or OBJ'] },
      { id: 'stations', label: 'Stations', img: 'station', head: 'Whole stations, put together', text: 'A construction plan shown as the station it builds – every module where the plan puts it.', list: ['Station modules in 3D', 'Build costs and blueprints', 'Stations each faction owns at the start', 'Coarser detail where a station is huge'] },
      { id: 'map', label: 'Galaxy map', img: 'map', head: 'The universe on one screen', text: 'Clusters on their hex grid, coloured by who owns them when the game starts.', list: ['Owner, sunlight, economy, security, resources', 'New clusters, sectors and gates', 'Resource regions per sector', 'A mod’s own galaxy, too'] },
      { id: 'jobs', label: 'Jobs', img: 'jobs', head: 'Who flies what', text: 'Every job of every faction as a form – and the ships it can spawn, through the game’s ship lists.', list: ['Quotas per galaxy, cluster and sector', 'Ship selection by faction, kind and size', 'Orders and their settings', 'The share of every ship'] },
      { id: 'faces', label: 'Face recorder', img: 'face', head: 'Your face on an NPC', text: 'A webcam, a video or a phone’s face capture moves an NPC’s face – for a spoken line or an animation of its own.', list: ['Tracked on your PC, nothing sent anywhere', 'Lip sync for the game’s spoken lines', 'Curves you can fine-tune afterwards', 'Export as glTF or CSV'] },
      { id: 'texts', label: 'Translations', img: 'translate', head: 'Every language, where the text is', text: 'Open any name or description into all languages of the game and change one of them.', list: ['16 game languages side by side', 'The other languages keep their wording', 'Written into your mod’s text files', 'Missing wording marked'] },
      { id: 'missions', label: 'Missions', img: 'mission', head: 'Missions, step by step', text: 'The course of every mission as steps you can read, change, add and remove, and new missions from building blocks.', list: ['Names, texts, rewards and difficulty', 'Tells you when a step is needed elsewhere', 'Checked against the script schema', 'Your own missions in your mod'] },
      { id: 'scripts', label: 'Scripts', img: 'script', head: 'What happens, and when', text: 'Triggers, conditions and actions as readable steps, with the names of what they touch as links.', list: ['On an event, regularly or at the start', 'Steps and source, one draft', 'Every ship, ware and faction shows who uses it', 'Checked against the game’s own schema'] },
      { id: 'research', label: 'Research tree', img: 'tree', head: 'What needs what', text: 'All research as a tree. Click one to see its whole way, drag from one to another to connect them.', list: ['Lines drawn and removed with the mouse', 'Circles are refused, with the reason', 'Time of one and of everything before it', 'Research of your own, with costs in any ware'] },
      { id: 'changes', label: 'My mod', img: 'mymod', head: 'Everything your mod does', text: 'Changed, new and removed in one list, with the game’s value struck through beside yours.', list: ['One click takes a single change back', 'Take wares, jobs or ships out of the game', 'Bring removed ones back any time', 'Install, build and check from the same place'] },
      { id: 'ui', label: 'Interface', img: 'ui', head: 'Menus inside the game', text: 'Put a menu together from texts, values and buttons and see it laid out as the game shows it.', list: ['Values such as money, sector and standing', 'Buttons that cost, reward or open a page', 'Colours of single places', 'Your own pictures and symbols'] },
      { id: 'ai', label: 'AI assistants', img: 'ai', head: 'Your assistant, at the same desk', text: 'X4Kit is an MCP server. Ask Claude or Cursor to rebalance prices or build a mission, and see every change in the window.', list: ['Nearly everything the editor can do', 'In your open window or without it', 'Shows a patch before it writes it', 'Switched off with one click'] },
      { id: 'forms', label: 'Forms', img: 'ware', head: 'Forms instead of XML', text: 'Every value a page of its own, with the game’s value beside yours.', list: ['Prices on a slider', 'Recipes as rows, references as links', 'A compare table for a whole kind', 'A preview of exactly what gets written'] },
    ],
    de: [
      { id: 'ships', label: 'Schiffe in 3D', img: 'ship', head: 'Jedes Schiff, ausgerüstet nach Wunsch', text: 'Die Modelle des Spiels mit Materialien, Lackierung und Lichtern. Plätze füllen und das Ergebnis sofort sehen.', list: ['Triebwerke, Waffen, Türme und Schilde je Platz', 'Lackierung der Besitzer und Lack-Mods', 'Loadouts und Startschiffe von hier speichern', 'Eigene Rümpfe aus GLB, glTF, FBX oder OBJ'] },
      { id: 'stations', label: 'Stationen', img: 'station', head: 'Ganze Stationen, zusammengesetzt', text: 'Ein Bauplan als die Station, die er baut – jedes Modul dort, wo der Plan es hinsetzt.', list: ['Stationsmodule in 3D', 'Baukosten und Baupläne', 'Stationen jeder Fraktion zu Spielbeginn', 'Gröberes Detail bei riesigen Stationen'] },
      { id: 'map', label: 'Galaxiekarte', img: 'map', head: 'Das Universum auf einem Bildschirm', text: 'Cluster auf ihrem Hexraster, gefärbt danach, wem sie zu Spielbeginn gehören.', list: ['Besitzer, Sonnenlicht, Wirtschaft, Sicherheit, Rohstoffe', 'Neue Cluster, Sektoren und Tore', 'Rohstoffregionen je Sektor', 'Auch die eigene Galaxie einer Mod'] },
      { id: 'jobs', label: 'Jobs', img: 'jobs', head: 'Wer fliegt was', text: 'Jeder Job jeder Fraktion als Formular – und die Schiffe, die er schicken kann, über die Schiffslisten des Spiels.', list: ['Quoten je Galaxie, Cluster und Sektor', 'Schiffsauswahl nach Fraktion, Art und Größe', 'Befehle und ihre Einstellungen', 'Der Anteil jedes Schiffs'] },
      { id: 'faces', label: 'Gesichtsaufnahme', img: 'face', head: 'Dein Gesicht auf einem NPC', text: 'Webcam, Video oder die Gesichtsaufnahme eines Handys bewegen das Gesicht eines NPCs – für einen gesprochenen Satz oder eine eigene Animation.', list: ['Verfolgt auf deinem PC, nichts wird verschickt', 'Lippenbewegung für die Sätze des Spiels', 'Kurven, die du danach feinschleifen kannst', 'Export als glTF oder CSV'] },
      { id: 'texts', label: 'Übersetzungen', img: 'translate', head: 'Jede Sprache, wo der Text steht', text: 'Jeden Namen und jede Beschreibung in alle Sprachen des Spiels aufklappen und eine davon ändern.', list: ['16 Spielsprachen nebeneinander', 'Die anderen Sprachen behalten ihren Wortlaut', 'Geschrieben in die Textdateien deiner Mod', 'Fehlende Texte markiert'] },
      { id: 'missions', label: 'Missionen', img: 'mission', head: 'Missionen, Schritt für Schritt', text: 'Der Ablauf jeder Mission als Schritte, die du lesen, ändern, hinzufügen und entfernen kannst, und neue Missionen aus Bausteinen.', list: ['Namen, Texte, Belohnungen und Schwierigkeit', 'Sagt dir, wenn ein Schritt anderswo gebraucht wird', 'Geprüft gegen das Skript-Schema', 'Eigene Missionen in deiner Mod'] },
      { id: 'scripts', label: 'Skripte', img: 'script', head: 'Was passiert, und wann', text: 'Auslöser, Bedingungen und Aktionen als lesbare Schritte, mit Links auf alles, was sie betreffen.', list: ['Bei einem Ereignis, regelmäßig oder zu Beginn', 'Schritte und Quelltext, ein Entwurf', 'Schiffe, Waren und Fraktionen zeigen, wer sie nutzt', 'Geprüft gegen das Schema des Spiels'] },
      { id: 'research', label: 'Forschungsbaum', img: 'tree', head: 'Was setzt was voraus', text: 'Alle Forschungen als Baum. Ein Klick zeigt den ganzen Weg, ein Ziehen von einer zur anderen verbindet sie.', list: ['Linien mit der Maus ziehen und entfernen', 'Kreise werden abgelehnt, mit Begründung', 'Dauer einer Forschung und von allem davor', 'Eigene Forschungen, Kosten in jeder Ware'] },
      { id: 'changes', label: 'Meine Mod', img: 'mymod', head: 'Alles, was deine Mod tut', text: 'Geändert, neu und entfernt in einer Liste, der Wert des Spiels durchgestrichen neben deinem.', list: ['Ein Klick nimmt eine einzelne Änderung zurück', 'Waren, Jobs oder Schiffe aus dem Spiel nehmen', 'Entferntes jederzeit wiederherstellen', 'Installieren, bauen und prüfen am selben Ort'] },
      { id: 'ui', label: 'Oberfläche', img: 'ui', head: 'Menüs im Spiel', text: 'Ein Menü aus Texten, Werten und Knöpfen zusammenstellen und sehen, wie das Spiel es zeigt.', list: ['Werte wie Geld, Sektor und Ansehen', 'Knöpfe, die kosten, belohnen oder eine Seite öffnen', 'Farben einzelner Stellen', 'Eigene Bilder und Symbole'] },
      { id: 'ai', label: 'KI-Assistenten', img: 'ai', head: 'Dein Assistent am selben Tisch', text: 'X4Kit ist ein MCP-Server. Lass Claude oder Cursor Preise ausgleichen oder eine Mission bauen und sieh jede Änderung im Fenster.', list: ['Fast alles, was der Editor kann', 'Im offenen Fenster oder ohne', 'Zeigt den Patch, bevor er geschrieben wird', 'Mit einem Klick abgeschaltet'] },
      { id: 'forms', label: 'Formulare', img: 'ware', head: 'Formulare statt XML', text: 'Jeder Wert mit eigener Seite, der Wert des Spiels neben deinem.', list: ['Preise auf einem Schieber', 'Rezepte als Zeilen, Verweise als Links', 'Eine Vergleichstabelle für eine ganze Art', 'Eine Vorschau dessen, was geschrieben wird'] },
    ],
  };
  const words = {
    en: { latest: 'Latest build', newBuild: 'New build:', copied: 'Copied', copyFail: 'Select and copy', open: 'Open screenshot:', shot: 'Screenshot' },
    de: { latest: 'Neueste Version', newBuild: 'Neue Version:', copied: 'Kopiert', copyFail: 'Markieren und kopieren', open: 'Screenshot öffnen:', shot: 'Screenshot' },
  };
  let lang = 'en';

  /* ---------- nav ---------- */
  const nav = document.getElementById('nav');
  const onScroll = () => nav.classList.toggle('scrolled', scrollY > 10);
  addEventListener('scroll', onScroll, { passive: true }); onScroll();
  const menuBtn = document.getElementById('menuBtn');
  const closeMenu = (returnFocus = false) => {
    nav.classList.remove('open');
    menuBtn.setAttribute('aria-expanded', 'false');
    if (returnFocus) menuBtn.focus();
  };
  menuBtn.addEventListener('click', () => menuBtn.setAttribute('aria-expanded', String(nav.classList.toggle('open'))));
  document.querySelectorAll('#navLinks a').forEach(a => a.addEventListener('click', () => closeMenu()));
  addEventListener('resize', () => { if (innerWidth > 760) closeMenu(); }, { passive: true });
  addEventListener('keydown', e => { if (e.key === 'Escape' && nav.classList.contains('open')) closeMenu(true); });

  /* ---------- reveal on scroll ---------- */
  const io = new IntersectionObserver(entries => entries.forEach(e => {
    if (e.isIntersecting) { e.target.classList.add('in'); io.unobserve(e.target); }
  }), { threshold: .12, rootMargin: '0px 0px -40px 0px' });
  document.querySelectorAll('.reveal').forEach(el => io.observe(el));
  requestAnimationFrame(() => setTimeout(() => document.getElementById('heroShot').classList.add('in'), 120));

  /* ---------- card spotlight ---------- */
  document.querySelectorAll('.card').forEach(card => {
    const move = e => {
      const r = card.getBoundingClientRect();
      card.style.setProperty('--mx', (e.clientX - r.left) + 'px');
      card.style.setProperty('--my', (e.clientY - r.top) + 'px');
      card.classList.add('spotlight-active');
    };
    const clear = () => card.classList.remove('spotlight-active');
    card.addEventListener('pointermove', move, { passive: true });
    card.addEventListener('pointerleave', clear);
    card.addEventListener('pointercancel', clear);
    card.addEventListener('pointerup', e => { if (e.pointerType !== 'mouse') clear(); });
  });

  /* ---------- showcase ---------- */
  const tabs = document.getElementById('tabs');
  const img = document.getElementById('stageImg');
  const panel = document.getElementById('showcasePanel');
  let auto = null, current = 0;
  const list = () => scenes[lang];
  const stopAuto = () => { clearInterval(auto); auto = null; tabs.classList.remove('auto'); };
  const show = (i, focus) => {
    current = i;
    const s = list()[i];
    tabs.querySelectorAll('.tab').forEach((t, k) => {
      t.setAttribute('aria-selected', String(k === i));
      t.tabIndex = k === i ? 0 : -1;
    });
    panel.setAttribute('aria-labelledby', `tab-${s.id}`);
    img.style.opacity = 0;
    const next = new Image();
    next.src = `assets/shots/${s.img}.webp`;
    const swap = () => { img.src = next.src; img.alt = s.head; img.style.opacity = 1; };
    next.decode ? next.decode().then(swap, swap) : (next.onload = swap);
    document.getElementById('stageHead').textContent = s.head;
    document.getElementById('stageText').textContent = s.text;
    document.getElementById('stageList').replaceChildren(...s.list.map(line => Object.assign(document.createElement('li'), { textContent: line })));
    if (focus) tabs.children[i].focus();
  };
  const buildTabs = () => {
    tabs.replaceChildren(...list().map((s, i) => {
      const b = document.createElement('button');
      Object.assign(b, { className: 'tab', type: 'button', id: `tab-${s.id}`, textContent: s.label });
      b.setAttribute('role', 'tab');
      b.setAttribute('aria-controls', 'showcasePanel');
      b.addEventListener('click', () => { show(i); stopAuto(); });
      b.addEventListener('keydown', e => {
        const n = list().length;
        const to = { ArrowRight: (i + 1) % n, ArrowLeft: (i + n - 1) % n, Home: 0, End: n - 1 }[e.key];
        if (to === undefined) return;
        e.preventDefault();
        show(to, true);
        stopAuto();
      });
      return b;
    }));
    show(current);
  };
  const startAuto = () => {
    if (reduced || auto) return;
    tabs.classList.add('auto');
    auto = setInterval(() => show((current + 1) % list().length), 6000);
  };
  new IntersectionObserver(([e]) => e.isIntersecting ? startAuto() : stopAuto(), { threshold: .4 }).observe(document.getElementById('showcase'));

  /* ---------- lightbox ---------- */
  const lb = document.getElementById('lightbox');
  const lbImg = lb.querySelector('img');
  const lbClose = lb.querySelector('.lightbox-close');
  let returnFocus = null;
  // fitted to the window first; a click on the picture shows its own size, the next one closes
  const openLb = t => {
    lb.classList.remove('full');
    lbImg.style.width = '';
    returnFocus = t;
    lbImg.src = t.currentSrc || t.src;
    lbImg.alt = t.alt || words[lang].shot;
    lb.classList.add('open');
    lb.setAttribute('aria-hidden', 'false');
    document.body.classList.add('modal-open');
    lbClose.focus();
  };
  const closeLb = () => {
    if (!lb.classList.contains('open')) return;
    lb.classList.remove('open');
    lb.setAttribute('aria-hidden', 'true');
    document.body.classList.remove('modal-open');
    if (returnFocus) returnFocus.focus();
  };
  document.querySelectorAll('.window img, .card.wide img').forEach(t => {
    t.tabIndex = 0;
    t.setAttribute('role', 'button');
    t.addEventListener('keydown', e => {
      if (e.key !== 'Enter' && e.key !== ' ') return;
      e.preventDefault();
      openLb(t);
    });
  });
  document.addEventListener('click', e => {
    const t = e.target.closest('.window img, .card.wide img');
    if (t) openLb(t);
  });
  lb.addEventListener('click', e => {
    if (e.target === lbImg && !lb.classList.contains('full') && lbImg.naturalWidth / devicePixelRatio > lbImg.clientWidth * 1.05) {
      const box = lbImg.getBoundingClientRect(), x = (e.clientX - box.x) / box.width, y = (e.clientY - box.y) / box.height;
      lb.classList.add('full');
      lbImg.style.width = lbImg.naturalWidth / devicePixelRatio + 'px';
      const scroll = lbImg.parentElement;  // the place clicked stays under the pointer
      scroll.scrollTo(x * lbImg.clientWidth - e.clientX, y * lbImg.clientHeight - e.clientY);
    } else closeLb();
  });
  addEventListener('keydown', e => {
    if (e.key === 'Escape') closeLb();
    if (e.key === 'Tab' && lb.classList.contains('open')) { e.preventDefault(); lbClose.focus(); }
  });

  /* ---------- counters ---------- */
  const cio = new IntersectionObserver(entries => entries.forEach(e => {
    if (!e.isIntersecting) return;
    cio.unobserve(e.target);
    const el = e.target, to = +el.dataset.count;
    if (reduced) return;
    const t0 = performance.now(), dur = 1400;
    const tick = t => {
      const p = Math.min(1, (t - t0) / dur);
      el.textContent = Math.round(to * (1 - Math.pow(1 - p, 3))).toLocaleString(lang);
      if (p < 1) requestAnimationFrame(tick);
    };
    requestAnimationFrame(tick);
  }), { threshold: .6 });
  document.querySelectorAll('[data-count]').forEach(el => cio.observe(el));

  /* ---------- languages ---------- */
  const english = new Map();
  document.querySelectorAll('[data-i18n], [data-i18n-html]').forEach(el => english.set(el, el.innerHTML));
  const setLang = next => {
    lang = next;
    document.documentElement.lang = lang;
    for (const [el, html] of english) {
      const key = el.dataset.i18n ?? el.dataset.i18nHtml;
      const text = lang === 'de' ? de[key] : undefined;
      if (text === undefined) el.innerHTML = html;
      else if (el.dataset.i18nHtml !== undefined) el.innerHTML = text;
      else el.textContent = text;
    }
    document.querySelectorAll('[data-lang]').forEach(b => b.setAttribute('aria-pressed', String(b.dataset.lang === lang)));
    document.querySelectorAll('.window img, .card.wide img').forEach(t => t.setAttribute('aria-label', `${words[lang].open} ${t.alt || words[lang].shot}`));
    buildTabs();
    renderRelease();
  };
  document.querySelectorAll('[data-lang]').forEach(b => b.addEventListener('click', () => {
    setLang(b.dataset.lang);
    try { localStorage.setItem('x4kit.site.language', lang); } catch { }  // only a choice of one's own is kept
  }));

  /* ---------- latest release ---------- */
  let release = null;
  const renderRelease = () => {
    if (!release) return;
    const { rel, zip } = release;
    const date = new Date(rel.published_at).toLocaleDateString(lang, { year: 'numeric', month: 'short', day: 'numeric' });
    const size = zip ? (zip.size / 1048576).toFixed(0) + ' MB' : '';
    document.getElementById('releaseLine').innerHTML = [`${words[lang].latest} ${date}`, size, 'Windows 10 / 11', lang === 'de' ? de['hero.portable'] : 'X4: Foundations 8.00 and 9.00'].filter(Boolean).map(p => `<span>${p}</span>`).join('');
    document.getElementById('heroBadge').textContent = `${words[lang].newBuild} ${date}`;
    document.getElementById('releaseNote')?.remove();
  };
  fetch(`https://api.github.com/repos/${REPO}/releases/latest`, { headers: { Accept: 'application/vnd.github+json' } })
    .then(r => r.ok ? r.json() : Promise.reject(r.status))
    .then(rel => {
      const zip = (rel.assets || []).find(a => /\.zip$/i.test(a.name));
      document.querySelectorAll('[data-release]').forEach(a => a.href = zip ? zip.browser_download_url : rel.html_url);
      release = { rel, zip };
      renderRelease();
    })
    .catch(() => { });

  let saved = null;
  try { saved = localStorage.getItem('x4kit.site.language'); } catch { }
  setLang(saved ?? (/^de\b/i.test(navigator.languages?.[0] ?? navigator.language) ? 'de' : 'en'));  // English, unless the browser prefers German

  /* ---------- copy ---------- */
  document.querySelectorAll('.copy').forEach(b => b.addEventListener('click', async () => {
    try { await navigator.clipboard.writeText(b.dataset.copy); b.textContent = words[lang].copied; }
    catch { b.textContent = words[lang].copyFail; }
    setTimeout(() => { b.textContent = lang === 'de' ? de['ai.copy'] : 'Copy'; }, 1600);
  }));

  /* ---------- stars: flying through space ---------- */
  const cv = document.getElementById('stars');
  if (!reduced && cv.getContext) {
    const ctx = cv.getContext('2d');
    const host = cv.parentElement;
    let w, h, dpr, stars = [];
    const spawn = far => ({ x: (Math.random() - .5) * 2, y: (Math.random() - .5) * 2, z: far ? 1 : Math.random(), hue: Math.random() < .12 ? 38 : 195 });
    const resize = () => {
      dpr = Math.min(2, devicePixelRatio || 1);
      w = Math.max(1, host.clientWidth);
      h = Math.max(1, host.clientHeight);
      cv.width = Math.round(w * dpr);
      cv.height = Math.round(h * dpr);
      ctx.setTransform(dpr, 0, 0, dpr, 0, 0);
      stars = Array.from({ length: Math.round(Math.min(260, w / 5)) }, () => spawn(false));
    };
    let visible = true;
    new IntersectionObserver(([e]) => visible = e.isIntersecting).observe(cv);
    const loop = () => {
      if (visible) {
        ctx.clearRect(0, 0, w, h);
        const cx = w * .62, cy = h * .42, scale = Math.max(w, h) * .6;
        for (const s of stars) {
          const pz = s.z;
          s.z -= .0016;
          if (s.z <= .02) { Object.assign(s, spawn(true)); continue; }
          const x = cx + (s.x / s.z) * scale, y = cy + (s.y / s.z) * scale;
          const px = cx + (s.x / pz) * scale, py = cy + (s.y / pz) * scale;
          if (x < -20 || x > w + 20 || y < -20 || y > h + 20) { Object.assign(s, spawn(true)); continue; }
          const a = Math.min(1, (1 - s.z) * 1.4);
          ctx.strokeStyle = `hsla(${s.hue}, 100%, ${s.hue === 38 ? 64 : 76}%, ${a})`;
          ctx.lineWidth = Math.max(.6, (1 - s.z) * 2.2);
          ctx.beginPath(); ctx.moveTo(px, py); ctx.lineTo(x, y); ctx.stroke();
        }
      }
      requestAnimationFrame(loop);
    };
    'ResizeObserver' in window ? new ResizeObserver(resize).observe(host) : addEventListener('resize', resize, { passive: true });
    resize();
    requestAnimationFrame(loop);
  }
})();
