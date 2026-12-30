// On the page of something new: which field it is made for, and the way back there
import { t } from "../i18n";
import { openDocument } from "../shell/workbench";
import { Button } from "../ui";
import { dropMaking, useMaking } from "./making";

export function MakingBanner({ doc }: { doc: string }) {
  const m = useMaking();
  if (!m || m.at !== doc) return null;
  return (
    <div className="ui-banner ui-banner-info making-banner" role="status" data-making>
      <div className="ui-banner-text">
        {m.entered ? t("Entered as \u201C%1\u201D in %2. Save it there, too.", m.field, m.name) : t("For \u201C%1\u201D in %2. As soon as it is in your mod, it is entered there.", m.field, m.name)}
      </div>
      <Button variant="quiet" onClick={() => (openDocument(m.from), m.entered && dropMaking())}>{t("Back to %1", m.name)}</Button>
      {m.entered ? <Button variant="quiet" onClick={dropMaking}>{t("Stay here")}</Button> : <Button variant="quiet" onClick={dropMaking}>{t("Do not enter it")}</Button>}
    </div>
  );
}
