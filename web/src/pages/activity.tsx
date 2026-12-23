import { keepPreviousData, useQuery } from "@tanstack/react-query"
import { Search } from "lucide-react"
import { useEffect, useState } from "react"
import { useSearchParams } from "react-router"

import { api, call } from "@/api/client"
import { ActivityList } from "@/components/activity"
import { Empty, ErrorNote, LoadingRows, Page, Pager } from "@/components/common"
import { Input } from "@/components/ui/input"
import { Select, SelectContent, SelectItem, SelectTrigger, SelectValue } from "@/components/ui/select"

const kinds = [
  ["all", "Everything"],
  ["auth.", "Windows sign-ins"],
  ["method.", "Enrollment"],
  ["offline.", "Offline sign-in"],
  ["recovery.", "Recovery codes"],
  ["user.", "User changes"],
  ["machine.", "Machines"],
  ["token.", "Enrollment tokens"],
  ["directory.", "Directory sync"],
  ["admin.", "Administrators"],
  ["settings.", "Settings"],
] as const

const outcomes = [
  ["all", "Any result"],
  ["success", "Accepted"],
  ["failure", "Rejected"],
  ["info", "Changes"],
] as const

export function ActivityPage() {
  const [params, setParams] = useSearchParams()
  const type = params.get("type") || "all"
  const outcome = (params.get("outcome") || "all") as (typeof outcomes)[number][0]
  const page = Number(params.get("page") || 1)
  const set = (k: string, v: string) => {
    const p = new URLSearchParams(params)
    if (v === "all") p.delete(k)
    else p.set(k, v)
    if (k !== "page") p.delete("page")
    setParams(p)
  }

  const [text, setText] = useState(params.get("q") || "")
  const [q, setQ] = useState(text.trim())
  useEffect(() => {
    const t = setTimeout(() => setQ(text.trim()), 250)
    return () => clearTimeout(t)
  }, [text])
  useEffect(() => {
    if (q === (params.get("q") || "")) return
    const p = new URLSearchParams(params)
    if (q) p.set("q", q)
    else p.delete("q")
    p.delete("page")
    setParams(p, { replace: true })
  }, [q]) // eslint-disable-line react-hooks/exhaustive-deps

  const events = useQuery({
    queryKey: ["audit", { q, type, outcome, page }],
    queryFn: () =>
      call(
        api.GET("/audit-events", {
          params: {
            query: {
              q: q || undefined,
              type: type === "all" ? undefined : type,
              outcome: outcome === "all" ? undefined : outcome,
              page,
              page_size: 50,
            },
          },
        }),
      ),
    placeholderData: keepPreviousData,
    refetchInterval: page === 1 ? 15_000 : false,
  })

  return (
    <Page
      title="Activity"
      description="Every second-factor check at a Windows sign-in, every enrollment and every change made in this console."
    >
      <div className="mb-4 flex flex-wrap items-center gap-3">
        <div className="relative w-full max-w-xs">
          <Search className="pointer-events-none absolute top-1/2 left-2.5 size-4 -translate-y-1/2 text-muted-foreground" />
          <Input className="pl-8" placeholder="Search user, machine or administrator" value={text} onChange={(e) => setText(e.target.value)} aria-label="Search activity" />
        </div>
        <Select value={type} onValueChange={(v) => set("type", v)}>
          <SelectTrigger className="w-52 bg-card" aria-label="Kind of activity">
            <SelectValue />
          </SelectTrigger>
          <SelectContent>
            {kinds.map(([v, l]) => (
              <SelectItem key={v} value={v}>
                {l}
              </SelectItem>
            ))}
          </SelectContent>
        </Select>
        <Select value={outcome} onValueChange={(v) => set("outcome", v)}>
          <SelectTrigger className="w-40 bg-card" aria-label="Result">
            <SelectValue />
          </SelectTrigger>
          <SelectContent>
            {outcomes.map(([v, l]) => (
              <SelectItem key={v} value={v}>
                {l}
              </SelectItem>
            ))}
          </SelectContent>
        </Select>
      </div>
      {events.isPending ? (
        <LoadingRows />
      ) : events.error ? (
        <ErrorNote error={events.error} />
      ) : events.data.items.length === 0 ? (
        <Empty title="No activity matches">{q ? "Try another name or filter." : "Try another filter."}</Empty>
      ) : (
        <>
          <ActivityList events={events.data.items} />
          <Pager page={events.data.page} pageSize={events.data.page_size} total={events.data.total} onPage={(p) => set("page", String(p))} />
        </>
      )}
    </Page>
  )
}
