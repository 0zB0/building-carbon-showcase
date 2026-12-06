import type { WholeLife } from '@building-carbon/contracts';

/** Material and energy preparation share one cancellable publication slot. */
export class WholeLifePlanPreparation {
  private current: AbortController | null = null;

  abort() {
    this.current?.abort();
    this.current = null;
  }

  begin() {
    this.abort();
    const controller = new AbortController();
    this.current = controller;
    return controller;
  }

  assertCurrent(controller: AbortController) {
    controller.signal.throwIfAborted();
    if (this.current !== controller)
      throw new DOMException('Priprava plana je bila nadomeščena.', 'AbortError');
  }

  complete(controller: AbortController) {
    this.assertCurrent(controller);
    this.current = null;
  }
}

/** Form requirements remain authoritative after advanced manual plan edits. */
export function assertWholeLifePlanIntent(
  value: unknown,
  strictInventory: boolean,
  wholeLife: boolean,
): asserts value is WholeLife.CalculationPlan {
  const plan = value as Partial<WholeLife.CalculationPlan> | null | undefined;
  if (!plan || !Array.isArray(plan.active_routes) || !Array.isArray(plan.report_sets))
    throw new Error('Najprej pripravi in preglej plan za izbrane vhode.');
  if (strictInventory && plan.allow_partial !== false)
    throw new Error('Zahteva za popolnost ne dovoljuje plana z delnim rezultatom.');
  if (
    plan.active_routes.includes('WHOLE_LIFE') !== wholeLife ||
    plan.report_sets.some((report) => report.whole_life_scope_allowed !== wholeLife)
  )
    throw new Error('Tokovi plana ne ustrezajo izbrani zahtevi za celotno življenjsko dobo.');
}
