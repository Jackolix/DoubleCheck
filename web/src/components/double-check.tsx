import type { AuditEvent } from "@/api/client"
import { cn } from "@/lib/utils"

/**
 * The two stages of a DoubleCheck sign-in: the Windows password (first
 * check) and the second factor (second check).
 *   pass    both accepted
 *   second  password accepted, second factor rejected
 *   first   rejected before the second factor
 *   locked  second factor refused because the account is locked
 *   none    not a sign-in
 */
export type CheckState = "pass" | "second" | "first" | "locked" | "none"

const labels: Record<CheckState, string> = {
  pass: "Password and second factor accepted",
  second: "Password accepted, second factor rejected",
  first: "Sign-in rejected",
  locked: "Password accepted, account locked",
  none: "",
}

export function checkState(e: Pick<AuditEvent, "type" | "outcome" | "details">): CheckState {
  const reason = (e.details as Record<string, unknown> | undefined)?.reason
  if (e.type === "auth.verify") {
    if (e.outcome === "success") return "pass"
    return reason === "ACCOUNT_LOCKED" ? "locked" : "second"
  }
  if (e.type === "admin.login") {
    if (e.outcome === "success") return "pass"
    return "first"
  }
  return "none"
}

export function DoubleCheck({ state, className }: { state: CheckState; className?: string }) {
  if (state === "none") {
    return <span className={cn("inline-block size-5", className)} aria-hidden />
  }
  const first = state === "first" ? "var(--fail)" : "var(--ok)"
  const second =
    state === "pass" ? "var(--ok)" : state === "locked" ? "var(--locked)" : state === "second" ? "var(--fail)" : "var(--border)"
  return (
    <svg viewBox="0 0 28 20" className={cn("h-5 w-7 shrink-0", className)} role="img" aria-label={labels[state]}>
      <title>{labels[state]}</title>
      {state === "first" ? (
        <path d="M3 5l8 10M11 5l-8 10" stroke={first} strokeWidth="2.4" strokeLinecap="round" fill="none" />
      ) : (
        <path d="M2 10.5l4.5 4.5L15 5" stroke={first} strokeWidth="2.4" strokeLinecap="round" strokeLinejoin="round" fill="none" />
      )}
      {state === "second" ? (
        <path d="M15 5l9 10M24 5l-9 10" stroke={second} strokeWidth="2.4" strokeLinecap="round" fill="none" />
      ) : state === "locked" ? (
        <g fill="none" stroke={second} strokeWidth="2">
          <rect x="15.5" y="9" width="9" height="7" rx="1.5" />
          <path d="M17.5 9V7a2.5 2.5 0 0 1 5 0v2" />
        </g>
      ) : state === "first" ? (
        <circle cx="20" cy="10" r="1.8" fill={second} />
      ) : (
        <path d="M11 15l13-10" stroke={second} strokeWidth="2.4" strokeLinecap="round" fill="none" />
      )}
    </svg>
  )
}

/** The DoubleCheck logo: two strokes, the second one in brass. */
export function Logo({ className }: { className?: string }) {
  return (
    <svg viewBox="0 0 32 32" className={cn("size-7", className)} aria-hidden>
      <path d="M5.5 17l4.5 4.5 9-11" fill="none" stroke="currentColor" strokeWidth="3" strokeLinecap="round" strokeLinejoin="round" />
      <path d="M14.5 21.5l9-11" fill="none" stroke="var(--brass)" strokeWidth="3" strokeLinecap="round" />
    </svg>
  )
}
