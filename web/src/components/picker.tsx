import { keepPreviousData, useQuery } from "@tanstack/react-query"
import { Loader2, Search, X } from "lucide-react"
import { useEffect, useState, type ReactNode } from "react"

import { ErrorNote, Tag } from "@/components/common"
import { Button } from "@/components/ui/button"
import { Input } from "@/components/ui/input"
import { Label } from "@/components/ui/label"

type Found = { id: string; name: string; description?: string }

/** Searches for things while the user types and lists the chosen ones as tags. */
export function Picker({
  id,
  label,
  placeholder,
  empty,
  nothing,
  hint,
  chosen,
  search,
  scope,
  disabled,
  readOnly,
  onChange,
}: {
  id: string
  label: string
  placeholder: string
  empty: string
  nothing: string
  hint: ReactNode
  chosen: { id: string; name: string; gone?: boolean }[]
  search: (q: string) => Promise<Found[]>
  /** What the results depend on besides the text. */
  scope?: string
  /** No searching yet; the chosen ones can still be removed. */
  disabled?: boolean
  /** Only lists the chosen ones. */
  readOnly?: boolean
  onChange: (ids: { id: string; name: string }[]) => void
}) {
  const [q, setQ] = useState("")
  const [dq, setDq] = useState("")
  useEffect(() => {
    const t = setTimeout(() => setDq(q.trim()), 300)
    return () => clearTimeout(t)
  }, [q])
  const searching = !disabled && !readOnly && dq.length > 0
  const found = useQuery({
    queryKey: [id, scope, dq],
    queryFn: () => search(dq),
    enabled: searching,
    retry: false,
    placeholderData: keepPreviousData,
  })
  const has = (x: string) => chosen.some((c) => c.id.toLowerCase() === x.toLowerCase())
  return (
    <div className="space-y-2">
      <Label htmlFor={id}>{label}</Label>
      <div className="flex flex-wrap gap-1.5">
        {chosen.length === 0 && <span className="text-muted-foreground">{empty}</span>}
        {chosen.map((c) => (
          <Tag key={c.id}>
            {c.name}
            {c.gone && <span className="font-normal">· removed</span>}
            {!readOnly && (
              <button type="button" onClick={() => onChange(chosen.filter((x) => x.id !== c.id))} aria-label={`Remove ${c.name}`}>
                <X className="size-3" />
              </button>
            )}
          </Tag>
        ))}
      </div>
      {!readOnly && (
        <div className="relative">
          <Search className="pointer-events-none absolute top-1/2 left-2.5 size-4 -translate-y-1/2 text-muted-foreground" />
          <Input
            id={id}
            className="px-8"
            placeholder={placeholder}
            value={q}
            disabled={disabled}
            onChange={(e) => setQ(e.target.value)}
            autoComplete="off"
            aria-describedby={`${id}-hint`}
          />
          {searching && found.isFetching && (
            <Loader2 className="absolute top-1/2 right-2.5 size-4 -translate-y-1/2 animate-spin text-muted-foreground" aria-label="Searching" />
          )}
        </div>
      )}
      {searching && found.error && <ErrorNote error={found.error} />}
      {searching && found.data && (
        <ul className="max-h-48 divide-y overflow-y-auto rounded-md border">
          {found.data.length === 0 && <li className="px-3 py-2 text-muted-foreground">{nothing}</li>}
          {found.data.map((f) => (
            <li key={f.id} className="flex items-center justify-between gap-2 px-3 py-1.5">
              <span className="min-w-0">
                {f.name}
                {f.description && <span className="block truncate text-xs text-muted-foreground">{f.description}</span>}
              </span>
              <Button type="button" size="sm" variant="ghost" disabled={has(f.id)} onClick={() => onChange([...chosen, { id: f.id, name: f.name }])}>
                {has(f.id) ? "Added" : "Add"}
              </Button>
            </li>
          ))}
        </ul>
      )}
      <p id={`${id}-hint`} className="text-xs text-muted-foreground">
        {hint}
      </p>
    </div>
  )
}
