import { ArrowRight, Eye, GitBranch } from 'lucide-react';
import { t, useLocale } from '../i18n';
import type { OrganizerVariant } from '../domain/organizerPackage';
import type { AssemblyEdit } from '../domain/organizerAssemblies';
import { organizerLoadPathScope } from '../domain/organizerLoadPaths';
import { Button } from './ui';
export function OrganizerLoadPathView({
  variant,
  selected,
  assemblies,
  visible,
  onShow,
}: {
  variant: OrganizerVariant;
  selected: string;
  assemblies: AssemblyEdit[];
  visible: boolean;
  onShow: () => void;
}) {
  useLocale();
  const scope = organizerLoadPathScope(variant, selected, assemblies);
  const label = (id: string) => {
    const e = variant.model.elements.find((e) => e.globalId === id)!;
    return `${e.tag} · ${e.storey}`;
  };
  return (
    <section className="assembly-load-scope" aria-label={t('Obseg predloga prenosa obtežb')}>
      <h4>
        <GitBranch size={15} aria-hidden="true" />
        {t('Povezani elementi v predlogu')}
      </h4>
      <p>
        {t('Dosegljivost po ročnih povezavah. Prispevne površine, deleži in sile niso izračunani.')}
      </p>
      <ul>
        {scope.nodes.map(({ element, depth, shared, upstreamNotDefined }) => (
          <li key={element.globalId}>
            <strong>{element.tag}</strong>
            <span>
              {element.storey} ·{' '}
              {depth === 0 ? t('Izbrani element') : t('Korak povezave: {0}', { 0: depth })}
            </span>
            {shared && (
              <span className="assembly-status">
                {t('Več predlaganih podpor · deleži niso določeni')}
              </span>
            )}
            {upstreamNotDefined && (
              <small>{t('Nadaljnji dotok obtežb ni opisan; to ne pomeni, da obtežb ni.')}</small>
            )}
          </li>
        ))}
      </ul>
      {scope.edges.map((e) => (
        <p className="assembly-scope-edge" key={`${e.from}:${e.to}`}>
          <span>{label(e.from)}</span>
          <ArrowRight size={13} aria-hidden="true" />
          <span>{label(e.to)}</span>
          <small>{e.evidence}</small>
        </p>
      ))}
      {!!scope.otherSupportEdges.length && (
        <div>
          <strong>{t('Druge predlagane podpore povezanih elementov')}</strong>
          {scope.otherSupportEdges.map((e) => (
            <p key={`${e.from}:${e.to}`}>
              {label(e.from)} → {label(e.to)}
              <small>{e.evidence}</small>
            </p>
          ))}
        </div>
      )}
      <Button
        variant="outline"
        aria-pressed={visible}
        disabled={!scope.edges.length && !visible}
        onClick={onShow}
      >
        <Eye size={14} />
        {visible ? t('Prikaži celoten izvorni model') : t('Prikaži samo povezane elemente')}
      </Button>
    </section>
  );
}
