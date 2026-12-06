import { fireEvent, render, screen, within } from '@testing-library/react';
import { expect, it } from 'vitest';
import {
  ComparisonBars,
  GwpComparisonCharts,
  SourceComparisonCharts,
} from '../src/pages/ResultsCharts';
import { assemblyPackage } from './fixtures/organizerAssembly';
import { evidenceStudy } from './fixtures/resultsEvidence';

it('distinguishes missing material quantities, absent materials and explicit zero, and switches units', () => {
  const source = assemblyPackage();
  source.variants[0].rows[0].mass = null;
  source.variants[0].rows[1].mass = '0';
  render(<SourceComparisonCharts variants={source.variants} />);
  const matrix = screen.getByRole('table', { name: 'Materialna slika variant' });
  const plaster = within(matrix).getByRole('row', { name: /Omet/u });
  expect(within(plaster).getByText('Ni podatka')).toBeVisible();
  expect(within(plaster).getByText('Ni v varianti')).toBeVisible();
  const insulation = within(matrix).getByRole('row', { name: /EPS/u });
  expect(within(insulation).getByText('0')).toBeVisible();
  fireEvent.click(screen.getByRole('button', { name: 'm³' }));
  expect(within(plaster).getByText('0,3')).toBeVisible();
  fireEvent.click(screen.getByRole('button', { name: 'm²' }));
  expect(
    screen.getByText('Površine slojev se prekrivajo; niso tlorisna površina stavbe.'),
  ).toBeVisible();
  expect(screen.getByRole('button', { name: 'm²' })).toHaveAttribute('aria-pressed', 'true');
});

it('plots negative and positive values on opposite sides of zero without treating null as zero', () => {
  const { container } = render(
    <ComparisonBars
      title="Signed GWP"
      unit="kg CO₂e"
      rows={[
        { label: 'Timber', value: '-10' },
        { label: 'Concrete', value: '10' },
        { label: 'Unknown', value: null },
      ]}
    />,
  );
  const plot = screen.getByRole('figure', { name: 'Signed GWP' });
  expect(within(plot).getByText(/^[−-]10 kg CO₂e$/u)).toBeVisible();
  expect(within(plot).getByText('10 kg CO₂e', { selector: 'strong' })).toBeVisible();
  expect(within(plot).getByText('Ni podatka')).toBeVisible();
  const bars = container.querySelectorAll('.results-bar-fill');
  expect(bars).toHaveLength(2);
  expect(bars[0]).toHaveStyle({ left: '0%', width: '50%' });
  expect(bars[1]).toHaveStyle({ left: '50%', width: '50%' });
});

it('keeps GWP methods in separate graphs with only the same known material scope', () => {
  const study = evidenceStudy();
  const materials = study.materials.slice(0, 2);
  materials[1].candidates[0].method = 'Different method';
  materials[1].candidates[0].factor = '-1';
  study.materials = materials;
  for (const variant of study.variants) {
    variant.rows = materials.map((material, index) => ({
      ...variant.rows[0],
      id: `${variant.id}:${index}`,
      material: material.name,
      mass: '10',
    }));
  }
  render(<GwpComparisonCharts study={study} choices={{}} />);
  expect(screen.getAllByRole('figure')).toHaveLength(2);
  expect(screen.getByRole('figure', { name: /Different method/u })).toHaveTextContent(
    /[−-]10 kg CO₂e/u,
  );
  expect(screen.getAllByText('Osnutek · A1–A3')).toHaveLength(2);
  expect(screen.getByRole('figure', { name: /EF 3.1/u })).not.toHaveTextContent(/[−-]10/u);
});
