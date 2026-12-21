import { useQuery } from "@tanstack/react-query"
import { Check, ExternalLink } from "lucide-react"
import { useState, type ReactNode } from "react"
import { Link } from "react-router"

import { api, call, type Schemas } from "@/api/client"
import { CopyValue } from "@/components/common"
import { Button } from "@/components/ui/button"
import { useMe, useRole } from "@/lib/session"
import { cn } from "@/lib/utils"

const wiki = "https://doublecheck.page/wiki/"
const guide = (anchor: string) => `${wiki}getting-started.html#${anchor}`

interface Step {
  key: string
  title: string
  done: boolean
  /** What to do, shown while it is the next step. */
  body: ReactNode
  /** Shown once done. */
  doneText?: ReactNode
  actions?: ReactNode
  more: string
}

/** The steps of the wiki's "Getting started" that are left for this server or
 * tenant, checked off from what the server knows. Shown on the overview until
 * the first user has a second factor. */
export function GettingStarted({ stats }: { stats: Schemas["Stats"] }) {
  const { data: me } = useMe()
  const { canWrite } = useRole()
  const multi = me?.mode === "multi"
  const tenantId = me?.tenant.id ?? ""
  const tokens = useQuery({ queryKey: ["tokens"], queryFn: () => call(api.GET("/enrollment-tokens")), enabled: canWrite })
  const rulesKey = `dc.getting-started.rules.${tenantId}`
  const [rulesSeen, setRulesSeen] = useState(() => localStorage.getItem(rulesKey) === "1")
  const markRules = () => {
    localStorage.setItem(rulesKey, "1")
    setRulesSeen(true)
  }

  const endpoint = `${window.location.origin}/api/v1`
  const https = window.location.protocol === "https:"
  const hasToken = (tokens.data?.length ?? 0) > 0
  const steps: Step[] = []
  if (!multi) {
    // Multi mode: the platform runs the server and its certificate.
    steps.push({
      key: "https",
      title: "Set up HTTPS",
      done: https,
      body: (
        <>
          The client only talks to the server over HTTPS, so give it a name and a certificate, or put it behind a reverse
          proxy, before you install it on a PC. Then open this console at its <span className="font-mono">https://</span>{" "}
          address.
        </>
      ),
      doneText: "The console is served over HTTPS.",
      actions: (
        <Button asChild variant="outline" size="sm">
          <a href={`${wiki}deployment/https.html`} target="_blank" rel="noreferrer">
            HTTPS and certificates <ExternalLink className="size-3.5" />
          </a>
        </Button>
      ),
      more: guide("3-set-up-https"),
    })
  }
  steps.push(
    {
      key: "rules",
      title: "Decide the rules",
      done: rulesSeen || stats.machines_total > 0,
      body: (
        <>
          The default policy asks everyone for a second factor. Change it to <em>Enrolled users only</em> before you
          install the client on the PCs of people who should not be asked yet, and turn on offline sign-in if laptops must
          work without reaching the server.
        </>
      ),
      doneText: "Change them under Policies and Settings at any time.",
      actions: (
        <>
          <Button asChild size="sm" onClick={markRules}>
            <Link to="/policies">Open the policies</Link>
          </Button>
          <Button variant="ghost" size="sm" onClick={markRules}>
            Keep the defaults
          </Button>
        </>
      ),
      more: guide("4-decide-the-rules"),
    },
    {
      key: "pc",
      title: "Protect a PC",
      done: stats.machines_total > 0,
      body: (
        <div className="space-y-3">
          <p>
            {hasToken ? (
              <>
                <Check className="mr-1 inline size-4 text-ok" aria-label="Done:" />
                You have an enrollment token.
              </>
            ) : (
              "Create an enrollment token: machines use it once, to register with this server."
            )}{" "}
            Install the client from the{" "}
            <a className="underline" href="https://github.com/Jackolix/DoubleCheck/releases/latest" target="_blank" rel="noreferrer">
              releases page
            </a>{" "}
            on a Windows PC, as an administrator, then restart it or sign out. It appears under Machines.
          </p>
          <CopyValue value={`msiexec /i DoubleCheck.msi /qn SERVER_ENDPOINT="${endpoint}" ENROLLMENT_TOKEN="dce_..."`} />
        </div>
      ),
      doneText: `${stats.machines_total === 1 ? "1 machine is" : `${stats.machines_total} machines are`} registered.`,
      actions: canWrite && (
        <Button asChild size="sm" variant={hasToken ? "outline" : "default"}>
          <Link to="/enrollment-tokens">{hasToken ? "Enrollment tokens" : "Create an enrollment token"}</Link>
        </Button>
      ),
      more: guide("5-protect-a-pc"),
    },
    {
      key: "enroll",
      title: "Enroll and sign in",
      done: stats.users_enrolled > 0,
      body: (
        <>
          Sign in on that PC with a normal Windows account. After the password, DoubleCheck asks for an authenticator app
          or a YubiKey; from then on every sign-in asks for a code. Users can also come from{" "}
          <Link className="underline" to="/directory">
            Active Directory or Entra ID
          </Link>
          .
        </>
      ),
      actions: (
        <Button asChild size="sm" variant="outline">
          <Link to="/users">Users</Link>
        </Button>
      ),
      more: guide("6-enroll-and-sign-in"),
    },
  )

  const next = steps.findIndex((s) => !s.done)
  const done = steps.filter((s) => s.done).length
  return (
    <section className="mb-10 rounded-lg border bg-card" aria-labelledby="gs-title">
      <header className="flex flex-wrap items-baseline justify-between gap-2 border-b px-6 py-4">
        <div>
          <h2 id="gs-title" className="text-lg font-semibold">
            Getting started
          </h2>
          <p className="text-muted-foreground">
            {multi ? `Protect the first PC of ${me?.tenant.name}.` : "From a new server to a first PC that asks for a second factor."}
          </p>
        </div>
        <span className="text-sm text-muted-foreground tabular-nums">
          {done} of {steps.length} done
        </span>
      </header>
      <ol className="divide-y">
        {steps.map((s, i) => {
          const current = i === next
          return (
            <li key={s.key} className={cn("flex gap-4 px-6 py-4", current && "bg-muted/40")} aria-current={current ? "step" : undefined}>
              <span
                className={cn(
                  "mt-0.5 grid size-7 shrink-0 place-items-center rounded-full border text-sm font-semibold tabular-nums",
                  s.done && "border-transparent bg-ok-soft text-ok",
                  current && "border-brass text-foreground",
                  !s.done && !current && "text-muted-foreground",
                )}
              >
                {s.done ? <Check className="size-4" aria-label="Done" /> : i + 1}
              </span>
              <div className="min-w-0 flex-1">
                <div className="flex flex-wrap items-baseline justify-between gap-x-4">
                  <h3 className={cn("font-medium", !s.done && !current && "text-muted-foreground")}>{s.title}</h3>
                  <a className="text-sm text-muted-foreground hover:underline" href={s.more} target="_blank" rel="noreferrer">
                    In the guide
                  </a>
                </div>
                {current ? (
                  <>
                    <div className="mt-1 max-w-prose text-muted-foreground">{s.body}</div>
                    {s.actions && <div className="mt-3 flex flex-wrap gap-2">{s.actions}</div>}
                  </>
                ) : (
                  s.done && s.doneText && <p className="mt-0.5 text-sm text-muted-foreground">{s.doneText}</p>
                )}
              </div>
            </li>
          )
        })}
      </ol>
    </section>
  )
}
