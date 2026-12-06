import { t, useLocale } from '../i18n';
import { useMemo, useRef, useState } from 'react';
import type { ReactNode } from 'react';
import {
  flexRender,
  getCoreRowModel,
  getFilteredRowModel,
  useReactTable,
} from '@tanstack/react-table';
import type { ColumnDef } from '@tanstack/react-table';
import { useVirtualizer } from '@tanstack/react-virtual';
import { Button } from './ui';
import { Search } from 'lucide-react';
import './DataTable.css';

export type TableColumn<T> = Readonly<{
  key: string;
  title: string;
  heading?: ReactNode;
  value: (row: T) => unknown;
  render?: (row: T) => ReactNode;
}>;
export function DataTable<T>({
  data,
  columns,
  caption,
  next,
  loadingMore,
  minTableWidth,
  emptyContent,
  mobileRow,
}: {
  data: readonly T[];
  columns: readonly TableColumn<T>[];
  caption: string;
  next?: () => void;
  loadingMore?: boolean;
  minTableWidth?: number;
  emptyContent?: ReactNode;
  mobileRow?: (row: T) => ReactNode;
}) {
  useLocale();
  const [filter, setFilter] = useState('');
  const definitions = useMemo<ColumnDef<T>[]>(
    () =>
      columns.map((c) => ({
        id: c.key,
        header: () => c.heading ?? t(c.title),
        accessorFn: c.value,
        cell: (info) => (c.render ? c.render(info.row.original) : String(info.getValue() ?? '—')),
      })),
    [columns],
  );
  const table = useReactTable({
    data: data as T[],
    columns: definitions,
    getCoreRowModel: getCoreRowModel(),
    getFilteredRowModel: getFilteredRowModel(),
    state: { globalFilter: filter },
    onGlobalFilterChange: setFilter,
  });
  const scroll = useRef<HTMLDivElement>(null),
    rows = table.getRowModel().rows;
  const virtual = useVirtualizer({
    count: rows.length,
    getScrollElement: () => scroll.current,
    estimateSize: () => 49,
    overscan: 8,
    enabled: rows.length > 80,
  });
  const virtualRows = virtual.getVirtualItems();
  const shown = rows.length > 80 ? virtualRows.map((v) => rows[v.index]) : rows;
  return (
    <div className="data-table" data-empty={!rows.length || undefined} data-mobile-cards={mobileRow ? true : undefined}>
      <div className="table-tools">
        <span className="table-count" aria-live="polite">
          {t('{0} zadetkov', { 0: rows.length })}
          {filter ? t(' od {0}', { 0: data.length }) : ''}
          {next ? t(' · seznam je delen') : ''}
        </span>
        <label>
          <span className="sr-only">
            {t('Iskanje med naloženimi ')}
            {data.length}
            {t(' zapisi')}
          </span>
          <div className="table-search">
            <Search size={16} aria-hidden="true" />
            <input
              type="search"
              value={filter}
              onChange={(e) => setFilter(e.target.value)}
              placeholder={t('Filtriraj prikazane podatke')}
            />
          </div>
        </label>
      </div>
      <div ref={scroll} className="table-scroll" tabIndex={0} role="region" aria-label={t(caption)}>
        <table style={minTableWidth && rows.length ? { minWidth: minTableWidth } : undefined}>
          <caption className="sr-only">{t(caption)}</caption>
          <thead>
            {table.getHeaderGroups().map((group) => (
              <tr key={group.id}>
                {group.headers.map((header) => (
                  <th key={header.id} scope="col">
                    {flexRender(header.column.columnDef.header, header.getContext())}
                  </th>
                ))}
              </tr>
            ))}
          </thead>
          <tbody>
            {rows.length > 80 && virtualRows[0]?.start > 0 && (
              <tr aria-hidden="true">
                <td colSpan={columns.length} style={{ height: virtualRows[0].start, padding: 0 }} />
              </tr>
            )}
            {shown.map((row, position) => (
              <tr
                key={row.id}
                data-index={rows.length > 80 ? virtualRows[position]?.index : undefined}
                ref={rows.length > 80 ? virtual.measureElement : undefined}
              >
                {row.getVisibleCells().map((cell) => (
                  <td key={cell.id}>{flexRender(cell.column.columnDef.cell, cell.getContext())}</td>
                ))}
              </tr>
            ))}
            {rows.length > 80 && (
              <tr aria-hidden="true">
                <td
                  colSpan={columns.length}
                  style={{
                    height: Math.max(0, virtual.getTotalSize() - (virtualRows.at(-1)?.end ?? 0)),
                    padding: 0,
                  }}
                />
              </tr>
            )}
            {!rows.length && (
              <tr>
                <td colSpan={columns.length} className="table-empty">
                  {!filter && emptyContent ? emptyContent : t('Ni zadetkov med naloženimi zapisi.')}
                </td>
              </tr>
            )}
          </tbody>
        </table>
      </div>
      {mobileRow && (
        <ul className="table-mobile-list" aria-label={t(caption)}>
          {rows.map((row) => <li key={row.id}>{mobileRow(row.original)}</li>)}
          {!rows.length && <li className="table-mobile-empty">
            {!filter && emptyContent ? emptyContent : t('Ni zadetkov med naloženimi zapisi.')}
          </li>}
        </ul>
      )}
      {next && (
        <div className="table-footer">
          <Button variant="outline" onClick={next} disabled={loadingMore}>
            {loadingMore ? t('Nalagam …') : t('Naloži naslednje')}
          </Button>
        </div>
      )}
    </div>
  );
}
