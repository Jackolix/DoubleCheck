import { ChevronDown } from "lucide-react"
import { useState } from "react"
import { Link } from "react-router"

import type { AuditEvent } from "@/api/client"
import { checkState, DoubleCheck } from "@/components/double-check"
import { dateTime, fullDateTime } from "@/lib/format"
import { cn } from "@/lib/utils"

function Who({ e, hideUser, hideMachine }: { e: AuditEvent; hideUser?: boolean; hideMachine?: boolean }) {
  const parts: React.ReactNode[] = []
  if (e.user_name && !hideUser) {
    parts.push(
      e.user_id ? (
        <Link key="u" to={`/users/${e.user_id}`} className="font-medium text-foreground hover:underline">
          {e.user_name}
        </Link>
      ) : (
        <span key="u" className="font-medium text-foreground">
          {e.user_name}
        </span>
      ),
    )
  }
  if (e.machine_name && !hideMachine) {
    parts.push(
      e.machine_id ? (
        <Link key="m" to={`/machines/${e.machine_id}`} className="hover:underline">
          on {e.machine_name}
        </Link>
      ) : (
        <span key="m">on {e.machine_name}</span>
      ),
    )
  }
  if (e.actor_type === "admin") parts.push(<span key="a">by {e.actor_name}</span>)
  if (e.actor_type === "system" && e.actor_name !== "DoubleCheck") parts.push(<span key="s">by {e.actor_name}</span>)
  return <span className="flex flex-wrap gap-x-1.5 text-muted-foreground">{parts}</span>
}

/** A list of audit events; sign-ins show the double check. */
export function ActivityList({
  events,
  hideUser,
  hideMachine,
  compact,
}: {
  events: AuditEvent[]
  hideUser?: boolean
  hideMachine?: boolean
  compact?: boolean
}) {
  const [open, setOpen] = useState<string | null>(null)
  return (
    <ul className="divide-y rounded-lg border bg-card">
      {events.map((e) => {
        const state = checkState(e)
        const expanded = open === e.id
        const details = e.details ? Object.entries(e.details) : []
        return (
          <li key={e.id}>
            <div className={cn("flex items-start gap-3 px-4", compact ? "py-2.5" : "py-3")}>
              <span className="pt-0.5">
                {state === "none" ? (
                  <span
                    className={cn(
                      "mt-1.5 ml-2.5 block size-2 rounded-full",
                      e.outcome === "failure" ? "bg-fail" : "bg-muted-foreground/40",
                    )}
                    aria-hidden
                  />
                ) : (
                  <DoubleCheck state={state} />
                )}
              </span>
              <div className="min-w-0 flex-1">
                <div className="flex flex-wrap items-baseline justify-between gap-x-4">
                  <span className={cn(e.outcome === "failure" && "text-fail")}>{e.message}</span>
                  <time className="text-xs whitespace-nowrap text-muted-foreground" title={fullDateTime(e.at)} dateTime={e.at}>
                    {dateTime(e.at)}
                  </time>
                </div>
                <div className="flex flex-wrap items-center justify-between gap-x-4 text-xs">
                  <Who e={e} hideUser={hideUser} hideMachine={hideMachine} />
                  {!compact && (details.length > 0 || e.ip) && (
                    <button
                      className="inline-flex items-center gap-0.5 text-muted-foreground hover:text-foreground"
                      onClick={() => setOpen(expanded ? null : e.id)}
                      aria-expanded={expanded}
                    >
                      Details <ChevronDown className={cn("size-3.5 transition-transform", expanded && "rotate-180")} />
                    </button>
                  )}
                </div>
                {expanded && (
                  <dl className="mt-2 grid grid-cols-[max-content_1fr] gap-x-4 gap-y-1 rounded-md bg-muted px-3 py-2 text-xs">
                    <dt className="text-muted-foreground">Event</dt>
                    <dd className="font-mono">{e.type}</dd>
                    {e.ip && (
                      <>
                        <dt className="text-muted-foreground">IP address</dt>
                        <dd className="font-mono">{e.ip}</dd>
                      </>
                    )}
                    {details.map(([k, v]) => (
                      <div key={k} className="contents">
                        <dt className="text-muted-foreground">{k.replaceAll("_", " ")}</dt>
                        <dd className="font-mono break-all">{typeof v === "object" ? JSON.stringify(v) : String(v)}</dd>
                      </div>
                    ))}
                  </dl>
                )}
              </div>
            </div>
          </li>
        )
      })}
    </ul>
  )
}
