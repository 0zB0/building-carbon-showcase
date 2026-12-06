import * as THREE from 'three';
import { OrbitControls } from 'three/addons/controls/OrbitControls.js';
import { FragmentsModels, RenderedFaces } from '@thatopen/fragments';
import type { FragmentsModel } from '@thatopen/fragments';
import fragmentWorkerUrl from '@thatopen/fragments/worker?url';
import { abortable, fragmentBytes } from './artifact';
import { getPreferences, subscribePreferences } from '../preferences';
import { t } from '../i18n';

export type FragmentPick = Readonly<{ localId: number; guid: string | null }>;

/** One independently disposable model; no federated or editable browser model. */
export class FragmentScene {
  private readonly scene = new THREE.Scene();
  private readonly camera = new THREE.PerspectiveCamera(45, 1, 0.01, 10_000);
  private readonly renderer: THREE.WebGLRenderer;
  private readonly controls: OrbitControls;
  private readonly fragments = new FragmentsModels(fragmentWorkerUrl, { maxWorkers: 2 });
  private readonly observer: ResizeObserver;
  private readonly unsubscribePreferences: () => void;
  private frame = 0;
  private rendered = 0;
  private updating = false;
  private updateAgain = false;
  private disposed = false;
  private pending: FragmentsModel | null = null;
  private model: FragmentsModel | null = null;
  private pointer: { x: number; y: number } | null = null;
  private selectionVersion = 0;
  private readonly life = new AbortController();

  constructor(
    private readonly container: HTMLElement,
    private readonly modelId: string,
    private readonly onPick: (pick: FragmentPick | null) => void,
    private readonly onError: (error: unknown) => void,
  ) {
    this.renderer = new THREE.WebGLRenderer({
      antialias: true,
      alpha: false,
      preserveDrawingBuffer: false,
    });
    this.renderer.setPixelRatio(Math.min(window.devicePixelRatio || 1, 1.5));
    this.renderer.toneMapping = THREE.ACESFilmicToneMapping;
    this.renderer.toneMappingExposure = 1;
    this.renderer.setClearColor(getPreferences().theme === 'dark' ? 0x171717 : 0xfafafa);
    const canvas = this.renderer.domElement;
    canvas.tabIndex = 0;
    canvas.setAttribute(
      'aria-label',
      t('Model IFC. Izbira elementov je dosegljiva tudi v besedilnem seznamu.'),
    );
    this.controls = new OrbitControls(this.camera, canvas);
    this.controls.enableDamping = false;
    this.controls.listenToKeyEvents(canvas);
    this.controls.addEventListener('change', this.update);
    canvas.addEventListener('pointerdown', this.pointerDown);
    canvas.addEventListener('pointerup', this.pointerUp);
    canvas.addEventListener('webglcontextlost', this.contextLost);
    document.addEventListener('visibilitychange', this.update);
    this.scene.add(new THREE.AmbientLight(0xffffff, 0.65));
    const light = new THREE.DirectionalLight(0xffffff, 1.4);
    light.position.set(8, 12, 6);
    this.scene.add(light);
    container.append(canvas);
    this.observer = new ResizeObserver(this.resize);
    this.observer.observe(container);
    this.unsubscribePreferences = subscribePreferences(() => {
      this.renderer.setClearColor(getPreferences().theme === 'dark' ? 0x171717 : 0xfafafa);
      canvas.setAttribute(
        'aria-label',
        t('Model IFC. Izbira elementov je dosegljiva tudi v besedilnem seznamu.'),
      );
      this.invalidate();
    });
    this.resize();
    this.invalidate();
  }
  async load(blob: Blob, signal: AbortSignal) {
    const bytes = await fragmentBytes(blob, signal);
    signal.throwIfAborted();
    const loading = this.fragments.load(bytes, {
      modelId: this.modelId,
      camera: this.camera,
      raw: true,
    });
    this.pending = this.fragments.models.list.get(this.modelId) ?? null;
    const model = await abortable(loading, signal);
    signal.throwIfAborted();
    if (this.disposed) return;
    this.model = model;
    model.onViewUpdated.add(this.invalidate);
    this.scene.add(model.object);
    this.fit(model.box);
    await abortable(this.fragments.update(true), signal);
    this.invalidate();
  }
  private draw = () => {
    this.frame = 0;
    if (this.disposed) return;
    try {
      if (!document.hidden) {
        this.renderer.render(this.scene, this.camera);
        this.renderer.domElement.dataset.renderCount = String(++this.rendered);
      }
    } catch (error) {
      this.onError(error);
      this.dispose();
      return;
    }
  };
  private invalidate = () => {
    if (!this.disposed && !document.hidden && !this.frame)
      this.frame = requestAnimationFrame(this.draw);
  };
  private resize = () => {
    if (this.disposed) return;
    const width = Math.min(4096, Math.max(1, this.container.clientWidth)),
      height = Math.min(2160, Math.max(1, this.container.clientHeight));
    this.camera.aspect = width / height;
    this.camera.updateProjectionMatrix();
    this.renderer.setSize(width, height, false);
    this.update();
  };
  private update = () => {
    if (this.disposed || document.hidden) return;
    this.invalidate();
    if (!this.model) return;
    if (this.updating) {
      this.updateAgain = true;
      return;
    }
    this.updating = true;
    void this.fragments
      .update()
      .then(this.invalidate)
      .catch((error) => {
        if (!this.disposed) this.onError(error);
      })
      .finally(() => {
        this.updating = false;
        if (this.updateAgain) {
          this.updateAgain = false;
          this.update();
        }
      });
  };
  private contextLost = (event: Event) => {
    event.preventDefault();
    this.onError(
      new Error(
        '3D kontekst je bil izgubljen. Zapri in ponovno odpri model; tabela ostane uporabna.',
      ),
    );
    this.dispose();
  };
  private pointerDown = (event: PointerEvent) => {
    this.pointer = event.button === 0 ? { x: event.clientX, y: event.clientY } : null;
  };
  private pointerUp = (event: PointerEvent) => {
    const start = this.pointer;
    this.pointer = null;
    if (!start || Math.hypot(start.x - event.clientX, start.y - event.clientY) > 5 || !this.model)
      return;
    const model = this.model,
      sequence = ++this.selectionVersion;
    void (async () => {
      const hit = await this.rpc(
        model.raycast({
          camera: this.camera,
          mouse: new THREE.Vector2(event.clientX, event.clientY),
          dom: this.renderer.domElement,
        }),
      );
      const guid = hit ? (await this.rpc(model.getGuidsByLocalIds([hit.localId])))[0] : null;
      if (!this.disposed && sequence === this.selectionVersion)
        this.onPick(hit ? { localId: hit.localId, guid } : null);
    })().catch((error) => {
      if (!this.disposed) this.onError(error);
    });
  };
  private rpc<T>(operation: Promise<T>) {
    return abortable(operation, AbortSignal.any([this.life.signal, AbortSignal.timeout(15_000)]));
  }
  private fit(box: THREE.Box3) {
    if (
      box.isEmpty() ||
      ![box.min.x, box.min.y, box.min.z, box.max.x, box.max.y, box.max.z].every(Number.isFinite)
    )
      throw new Error('Model nima uporabne prostorske meje.');
    const size = box.getSize(new THREE.Vector3()),
      center = box.getCenter(new THREE.Vector3());
    const distance =
      (Math.max(size.x, size.y, size.z, 0.1) /
        (2 * Math.tan(THREE.MathUtils.degToRad(this.camera.fov / 2)))) *
      1.8;
    this.camera.near = Math.max(0.001, distance / 10_000);
    this.camera.far = Math.max(distance * 100, 100);
    this.camera.position
      .copy(center)
      .add(new THREE.Vector3(1, 0.8, 1).normalize().multiplyScalar(distance));
    this.controls.target.copy(center);
    this.camera.updateProjectionMatrix();
    this.controls.update();
    this.camera.updateMatrixWorld(true);
    this.update();
  }
  async showGuid(guid: string | null) {
    const model = this.model;
    if (!model || this.disposed) return null;
    const version = ++this.selectionVersion;
    const localId = guid ? ((await this.rpc(model.getLocalIdsByGuids([guid])))[0] ?? null) : null;
    if (version !== this.selectionVersion || this.disposed) return null;
    await this.rpc(model.resetHighlight());
    if (localId !== null)
      await this.rpc(
        model.highlight([localId], {
          color: new THREE.Color(0x759d28),
          renderedFaces: RenderedFaces.TWO,
          opacity: 1,
          transparent: false,
        }),
      );
    await this.rpc(this.fragments.update(true));
    this.invalidate();
    return localId;
  }
  async focusGuid(guid: string) {
    if (!this.model || this.disposed) return;
    const id = (await this.rpc(this.model.getLocalIdsByGuids([guid])))[0];
    if (id != null) await this.fitSelection(id);
  }
  async visibleGuids(guids: string[] | null) {
    if (!this.model || this.disposed) return;
    if (guids === null) await this.rpc(this.model.resetVisible());
    else {
      const ids = await this.rpc(this.model.getLocalIdsByGuids(guids));
      await this.rpc(this.model.setVisible(undefined, false));
      await this.rpc(
        this.model.setVisible(
          ids.filter((id) => id != null),
          true,
        ),
      );
    }
    await this.rpc(this.fragments.update(true));
    this.invalidate();
  }
  async paintGuids(groups: { color: number; guids: string[] }[], selected: string | null) {
    if (!this.model || this.disposed) return;
    const model = this.model;
    await this.rpc(model.resetHighlight());
    for (const group of [
      ...groups,
      ...(selected ? [{ color: 0x256aab, guids: [selected] }] : []),
    ]) {
      if (this.disposed) return;
      const ids = (await this.rpc(model.getLocalIdsByGuids(group.guids))).filter(
        (id) => id != null,
      );
      if (ids.length)
        await this.rpc(
          model.highlight(ids, {
            color: new THREE.Color(group.color),
            renderedFaces: RenderedFaces.TWO,
            opacity: 1,
            transparent: false,
          }),
        );
    }
    await this.rpc(this.fragments.update(true));
    this.invalidate();
  }
  async fitSelection(localId: number) {
    if (this.model && !this.disposed) this.fit(await this.rpc(this.model.getMergedBox([localId])));
  }
  async isolate(localId: number) {
    if (!this.model || this.disposed) return;
    await this.rpc(this.model.setVisible(undefined, false));
    await this.rpc(this.model.setVisible([localId], true));
    await this.rpc(this.fragments.update(true));
    this.invalidate();
  }
  async reset() {
    if (!this.model || this.disposed) return;
    await this.rpc(this.model.resetVisible());
    await this.rpc(this.model.resetHighlight());
    this.fit(this.model.box);
    await this.rpc(this.fragments.update(true));
    this.invalidate();
  }
  dispose() {
    if (this.disposed) return;
    this.disposed = true;
    this.unsubscribePreferences();
    this.life.abort();
    ++this.selectionVersion;
    cancelAnimationFrame(this.frame);
    this.observer.disconnect();
    this.controls.removeEventListener('change', this.update);
    document.removeEventListener('visibilitychange', this.update);
    this.model?.onViewUpdated.remove(this.invalidate);
    this.controls.dispose();
    const canvas = this.renderer.domElement;
    canvas.removeEventListener('pointerdown', this.pointerDown);
    canvas.removeEventListener('pointerup', this.pointerUp);
    canvas.removeEventListener('webglcontextlost', this.contextLost);
    const model = this.model ?? this.pending;
    if (!this.model && model) this.fragments.abort(this.modelId);
    // The library normally releases its worker through model.dispose(). If a
    // worker failed to boot or answer, the public connection delete is the final bound.
    const force = window.setTimeout(() => {
      if (!model) return;
      try {
        model.threads.delete(this.modelId);
      } catch {
        /* already released */
      }
      model.object.removeFromParent();
      model.object.traverse((object) => {
        if (object instanceof THREE.Mesh) {
          object.geometry.dispose();
          for (const material of Array.isArray(object.material)
            ? object.material
            : [object.material])
            material.dispose();
        }
      });
      this.fragments.models.materials.dispose(this.modelId);
    }, 1500);
    void this.fragments.dispose().then(
      () => window.clearTimeout(force),
      () => {
        /* watchdog releases a failed worker */
      },
    );
    this.renderer.renderLists.dispose();
    this.renderer.dispose();
    this.renderer.forceContextLoss();
    canvas.width = 0;
    canvas.height = 0;
    canvas.remove();
    this.scene.clear();
  }
}
