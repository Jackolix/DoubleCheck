import { useQuery } from "@tanstack/react-query"
import { format } from "date-fns"
import { Link } from "react-router"
import { Bar, BarChart, CartesianGrid, ResponsiveContainer, Tooltip, XAxis, YAxis } from "recharts"

import { api, call, type Schemas } from "@/api/client"
import { ActivityList } from "@/components/activity"
import { Empty, ErrorNote, LoadingRows, Page, Section } from "@/components/common"
import { GettingStarted } from "@/components/getting-started"
import { ServerUpdateNotice } from "@/components/server-update"
import { Button } from "@/components/ui/button"
import { plural } from "@/lib/format"
import { useRole } from "@/lib/session"

function Coverage({ total, enrolled, exempt }: { total: number; enrolled: number; exempt: number }) {
  const pct = total === 0 ? 0 : Math.round((enrolled / total) * 100)
  const missing = total - enrolled
  return (
    <section className="mb-10" aria-label="Coverage">
      <p className="max-w-3xl text-2xl leading-snug font-semibold">
        {enrolled.toLocaleString()} of {plural(total, "user")} can pass the second factor.
      </p>
      <div
        className="mt-4 flex h-3 w-full max-w-3xl overflow-hidden rounded-full bg-muted"
        role="meter"
        aria-valuemin={0}
        aria-valuemax={100}
        aria-valuenow={pct}
        aria-label="Users with a second factor"
      >
        <div className="h-full bg-brass" style={{ width: `${pct}%` }} />
      </div>
      <p className="mt-2 text-muted-foreground">
        {missing === 0
          ? "Everyone who needs a second factor has one."
          : `${plural(missing, "user")} will be asked to enroll at their next Windows sign-in.`}
        {exempt > 0 && ` ${plural(exempt, "exempt account")} ${exempt === 1 ? "signs" : "sign"} in with the password only.`}
      </p>
    </section>
  )
}

function MachineFigure({ title, count, total, to, children }: { title: string; count: number; total: number; to: string; children: string }) {
  return (
    <div className="rounded-lg border bg-card p-5">
      <h3 className="text-muted-foreground">{title}</h3>
      <p className="mt-1 text-xl font-semibold">
        {count.toLocaleString()} of {total.toLocaleString()}
      </p>
      <Link to={to} className="mt-1 inline-block hover:underline">
        {children}
      </Link>
    </div>
  )
}

/** Contact, recovery codes and offline sign-in of the machines that are not blocked. */
function MachineCoverage({ stats: s }: { stats: Schemas["Stats"] }) {
  const total = s.machines_total - s.machines_blocked
  if (total === 0) return null
  const noCode = total - s.machines_with_recovery_code
  return (
    <Section title="Machines" description={s.machines_blocked > 0 ? `Not counting ${plural(s.machines_blocked, "blocked machine")}.` : undefined}>
      <div className="grid gap-4 md:grid-cols-3">
        <MachineFigure
          title="Seen in the last 24 hours"
          count={s.machines_seen_24h}
          total={total}
          to={s.machines_inactive > 0 ? "/machines?status=inactive" : "/machines"}
        >
          {s.machines_inactive > 0 ? `${plural(s.machines_inactive, "machine")} not seen for 7 days` : "All seen within 7 days"}
        </MachineFigure>
        <MachineFigure
          title="Recovery code ready"
          count={s.machines_with_recovery_code}
          total={total}
          to={noCode > 0 ? "/machines?status=no_recovery_code" : "/machines"}
        >
          {noCode > 0 ? `${plural(noCode, "machine")} without a recovery code` : "Every machine has one"}
        </MachineFigure>
        <MachineFigure
          title="Set up for offline sign-in"
          count={s.machines_with_offline_sign_in}
          total={total}
          to="/machines?status=offline_sign_in"
        >
          {s.machines_with_offline_sign_in > 0 ? "For at least one user each" : "No machine can check codes offline"}
        </MachineFigure>
      </div>
    </Section>
  )
}

function Attention({
  locked,
  notEnrolled,
  inactiveMachines,
  noRecoveryCode,
  outdatedMachines,
}: {
  locked: number
  notEnrolled: number
  inactiveMachines: number
  noRecoveryCode: number
  outdatedMachines: number
}) {
  const items = [
    locked > 0 && { to: "/users?status=locked", text: `${plural(locked, "user")} locked out`, tone: "text-locked" },
    notEnrolled > 0 && { to: "/users?status=not_enrolled", text: `${plural(notEnrolled, "user")} without a second factor`, tone: "" },
    inactiveMachines > 0 && { to: "/machines?status=inactive", text: `${plural(inactiveMachines, "machine")} not seen for 7 days`, tone: "" },
    noRecoveryCode > 0 && { to: "/machines?status=no_recovery_code", text: `${plural(noRecoveryCode, "machine")} without a recovery code`, tone: "" },
    outdatedMachines > 0 && { to: "/machines?outdated=true", text: `${plural(outdatedMachines, "machine")} with an outdated client`, tone: "" },
  ].filter(Boolean) as { to: string; text: string; tone: string }[]
  return (
    <div className="rounded-lg border bg-card p-5">
      <h2 className="mb-3 font-semibold">Needs attention</h2>
      {items.length === 0 ? (
        <p className="text-muted-foreground">Nothing right now.</p>
      ) : (
        <ul className="space-y-2">
          {items.map((i) => (
            <li key={i.to}>
              <Link to={i.to} className={`hover:underline ${i.tone}`}>
                {i.text}
              </Link>
            </li>
          ))}
        </ul>
      )}
    </div>
  )
}

export function OverviewPage() {
  const { mode } = useRole()
  const stats = useQuery({ queryKey: ["stats"], queryFn: () => call(api.GET("/stats")), refetchInterval: 30_000 })

  if (stats.isPending) return <Page title="Overview"><LoadingRows /></Page>
  if (stats.error) return <Page title="Overview"><ErrorNote error={stats.error} /></Page>
  const s = stats.data

  const chart = s.auth_daily.map((d) => ({ day: format(new Date(d.date), "d MMM"), Accepted: d.success, Rejected: d.failure }))

  return (
    <Page title="Overview">
      {/* In multi mode the platform administrators update the server. */}
      <ServerUpdateNotice enabled={mode === "single"} />
      {/* Until the first user has a second factor, the next steps come first. */}
      {s.users_enrolled === 0 && <GettingStarted stats={s} />}
      {s.users_total === 0 && s.machines_total === 0 ? null : (
        <>
          <Coverage total={s.users_total - s.users_exempt - s.users_disabled} enrolled={s.users_enrolled} exempt={s.users_exempt} />
          <div className="mb-10 grid gap-6 lg:grid-cols-[minmax(0,2fr)_minmax(0,1fr)]">
            <div className="rounded-lg border bg-card p-5">
              <div className="mb-4 flex flex-wrap items-baseline justify-between gap-2">
                <h2 className="font-semibold">Second-factor checks, last 14 days</h2>
                <span className="text-muted-foreground">
                  Last 24 hours: {s.auth_success_24h.toLocaleString()} accepted, {s.auth_failure_24h.toLocaleString()} rejected
                </span>
              </div>
              <div className="h-48">
                <ResponsiveContainer width="100%" height="100%">
                  <BarChart data={chart} barCategoryGap="22%">
                    <CartesianGrid vertical={false} stroke="var(--border)" />
                    <XAxis dataKey="day" tickLine={false} axisLine={false} fontSize={12} minTickGap={24} stroke="var(--muted-foreground)" interval="preserveStartEnd" />
                    <YAxis allowDecimals={false} tickLine={false} axisLine={false} fontSize={12} width={32} stroke="var(--muted-foreground)" />
                    <Tooltip
                      cursor={{ fill: "var(--muted)" }}
                      contentStyle={{ background: "var(--popover)", border: "1px solid var(--border)", borderRadius: 8, fontSize: 13 }}
                    />
                    <Bar dataKey="Accepted" stackId="a" fill="var(--chart-1)" isAnimationActive={false} />
                    <Bar dataKey="Rejected" stackId="a" fill="var(--chart-2)" radius={[3, 3, 0, 0]} isAnimationActive={false} />
                  </BarChart>
                </ResponsiveContainer>
              </div>
            </div>
            <Attention
              locked={s.users_locked}
              notEnrolled={s.users_total - s.users_exempt - s.users_disabled - s.users_enrolled}
              inactiveMachines={s.machines_inactive}
              noRecoveryCode={s.machines_total - s.machines_blocked - s.machines_with_recovery_code}
              outdatedMachines={s.machines_outdated}
            />
          </div>
          <MachineCoverage stats={s} />
          <Section
            title="Recent activity"
            actions={
              <Button asChild variant="outline" size="sm">
                <Link to="/activity">All activity</Link>
              </Button>
            }
          >
            {s.recent_events.length ? <ActivityList events={s.recent_events} compact /> : <Empty title="No activity yet" />}
          </Section>
        </>
      )}
    </Page>
  )
}
