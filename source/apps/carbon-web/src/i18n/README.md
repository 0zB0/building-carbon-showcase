# Interface language and appearance

The application supports Slovenian (`sl`) and English (`en`), and light/dark themes.
Controls are available in the app header and on connection screens. Preferences
are stored only in `building-carbon.ui-preferences.v1` in this browser. Blocked
storage falls back to preferences for the current tab. The synchronous public
bootstrap applies saved settings before styles load.

Use `t('Slovenian interface message')` at the presentation boundary and add its
English text to `en.json`. Components that call `t` subscribe with `useLocale()`;
this updates existing components without resetting forms, reviews or 3D models.
`getLocale()` supplies the locale for number/date formatting. Use numbered
placeholders, e.g. `t('Preglej {0}', { 0: document.name })`; leave inserted source
values intact. Known composed domain messages can be translated when displayed.

Do not translate identifiers, enum payloads, project names, product names, user
input, source quotations, original PDF contents or stored evidence. Generated
report data continues to use the original records. No translation requests occur
at runtime. The initial English catalog was drafted using the locally installed
Qwen model and reviewed for the main workflow; no paid provider was used.

Theme colours live in `styles.css` and `appearance.css`. Use semantic surface,
text and border variables for new components. PDF paper retains its original
colours. The Fragments renderer changes its clear colour without loading the
geometry again.

Run `npm run check:i18n`, `npm test`, and `npm run build` when changing this system.
The translation check verifies static-message coverage and placeholder parity;
browser checks are still needed for dynamically assembled labels and layout.
