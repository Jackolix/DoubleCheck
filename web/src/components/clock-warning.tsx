import { useSyncExternalStore } from "react"

import { serverClock } from "@/api/client"
import { clockTolerance, duration } from "@/lib/format"
import { cn } from "@/lib/utils"

/** Shown when the server's clock and this computer's differ. The server
 * checks one-time codes against its own clock, so a server that is off
 * rejects the codes of every authenticator app. */
export function ClockWarning({ className }: { className?: string }) {
  const offset = useSyncExternalStore(serverClock.subscribe, serverClock.offset)
  if (offset === null || Math.abs(offset) <= clockTolerance) return null
  return (
    <p role="alert" className={cn("bg-locked-soft py-3", className)}>
      The server's clock is {duration(offset)} {offset > 0 ? "ahead of" : "behind"} this computer's. If the server's clock is the
      wrong one, it rejects codes from authenticator apps: correct the time on the server.
    </p>
  )
}
