import { format, formatDistanceToNowStrict, isToday, isYesterday } from "date-fns"

export function relative(ts?: string | null, empty = "Never"): string {
  if (!ts) return empty
  const d = new Date(ts)
  const diff = Date.now() - d.getTime()
  if (diff >= 0 && diff < 45_000) return "Just now"
  return formatDistanceToNowStrict(d, { addSuffix: true })
}

export function dateTime(ts?: string | null): string {
  if (!ts) return ""
  const d = new Date(ts)
  if (isToday(d)) return `Today ${format(d, "HH:mm")}`
  if (isYesterday(d)) return `Yesterday ${format(d, "HH:mm")}`
  return format(d, "d MMM yyyy, HH:mm")
}

export function fullDateTime(ts?: string | null): string {
  return ts ? format(new Date(ts), "d MMM yyyy, HH:mm:ss") : ""
}

export function userKey(u: { username: string; domain?: string | null }): string {
  return u.domain ? `${u.domain}\\${u.username}` : u.username
}

export function accountTypeName(u: { account_type: string; domain: string }): string {
  switch (u.account_type) {
    case "local":
      return `Local account of ${u.domain}`
    case "entra":
      return "Microsoft Entra ID"
    default:
      return "Active Directory"
  }
}

const methodNames: Record<string, string> = {
  totp: "Authenticator app",
  yubikey_totp: "YubiKey (time-based)",
  yubikey_hotp: "YubiKey (counter)",
  yubikey_otp: "YubiKey (touch)",
  microsoft: "Microsoft MFA",
}

export function methodTypeName(t: string): string {
  return methodNames[t] ?? t
}

export function plural(n: number, one: string, many = one + "s"): string {
  return `${n.toLocaleString()} ${n === 1 ? one : many}`
}

/** A time span in words: "45 seconds", "2 minutes", "3 hours". */
export function duration(seconds: number): string {
  const s = Math.abs(Math.round(seconds))
  if (s < 90) return plural(s, "second")
  if (s < 90 * 60) return plural(Math.round(s / 60), "minute")
  if (s < 36 * 3600) return plural(Math.round(s / 3600), "hour")
  return plural(Math.round(s / 86400), "day")
}

/** Clocks that differ by more than this many seconds get a warning: a code
 * is valid for 30 seconds, and the one before and the one after are accepted. */
export const clockTolerance = 30
