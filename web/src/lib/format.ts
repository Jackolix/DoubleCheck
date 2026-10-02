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
}

export function methodTypeName(t: string): string {
  return methodNames[t] ?? t
}

export function plural(n: number, one: string, many = one + "s"): string {
  return `${n.toLocaleString()} ${n === 1 ? one : many}`
}
