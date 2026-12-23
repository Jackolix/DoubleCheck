import { useMutation, useQuery, useQueryClient } from "@tanstack/react-query"
import { useEffect, useState, type ReactNode } from "react"
import { Link } from "react-router"
import { toast } from "sonner"

import { api, call, errorMessage, type Settings } from "@/api/client"
import { ErrorNote, LoadingRows, Page } from "@/components/common"
import { MicrosoftMfaFields } from "@/components/microsoft-mfa"
import { checkHint, checkLabel } from "@/components/server-update"
import { Choice, NumberField, Toggle } from "@/components/settings-fields"
import { Button } from "@/components/ui/button"
import { useMeta, useRole } from "@/lib/session"

function Group({ title, description, children }: { title: string; description?: ReactNode; children: ReactNode }) {
  return (
    <section className="grid gap-4 border-b py-6 first:pt-0 last:border-b-0 md:grid-cols-[16rem_1fr] md:gap-10">
      <div>
        <h2 className="font-semibold">{title}</h2>
        {description && <p className="mt-1 text-muted-foreground">{description}</p>}
      </div>
      <div className="max-w-xl space-y-4">{children}</div>
    </section>
  )
}

const localAccounts = [
  [
    "included",
    "Same as other accounts",
    "Local accounts need a second factor, following the default policy. Each one enrolls separately on its own machine: PC01\\Administrator and PC02\\Administrator are two users.",
  ],
  ["password_only", "Password only", "Local accounts sign in with their Windows password alone. Choose this if you keep them only for emergencies."],
] as const

const lapsAccounts = [
  [
    "password_only",
    "LAPS password only",
    "The LAPS password is enough. LAPS already gives every machine its own password, changes it after use and records who read it.",
  ],
  [
    "technician_code",
    "Technician's code",
    "After the LAPS password, the technician enters their own user name and a code from their own second factor. Activity shows which technician used the account. If this server cannot be reached, the LAPS password alone is enough.",
  ],
] as const

export function SettingsPage() {
  const qc = useQueryClient()
  const { canWrite } = useRole()
  const meta = useMeta()
  const settings = useQuery({ queryKey: ["settings"], queryFn: () => call(api.GET("/settings")) })
  const [s, setS] = useState<Settings | null>(null)
  useEffect(() => {
    if (settings.data) setS(settings.data)
  }, [settings.data])

  const save = useMutation({
    mutationFn: (body: Settings) => call(api.PUT("/settings", { body })),
    onSuccess: (d) => {
      qc.setQueryData(["settings"], d)
      qc.invalidateQueries({ queryKey: ["server-update"] })
      toast.success("Settings saved")
    },
    onError: (e) => toast.error(errorMessage(e)),
  })

  if (settings.isPending || !s) return <Page title="Settings">{settings.error ? <ErrorNote error={settings.error} /> : <LoadingRows />}</Page>
  const dirty = JSON.stringify(s) !== JSON.stringify(settings.data)
  const set = (patch: Partial<Settings>) => setS({ ...s, ...patch })
  const ro = !canWrite

  return (
    <Page
      title="Settings"
      description={
        <>
          These rules are the same for every user and machine. Who is asked for a second factor, and how often, is set in{" "}
          <Link to="/policies" className="text-foreground underline underline-offset-2">
            Policies
          </Link>
          .
        </>
      }
    >
      <div className="rounded-lg border bg-card px-6 py-6">
        <Group title="Local accounts" description="Accounts that exist on one machine only, not in Active Directory or Entra ID. Microsoft accounts signed in on a PC count as local accounts. Each one appears under Users, tagged Local, after its first sign-in.">
          <Choice
            value={s.local_accounts}
            options={localAccounts}
            disabled={ro}
            onChange={(v) => set({ local_accounts: v })}
            extra={{
              included: !s.self_enrollment && (
                <p className="rounded-md border bg-muted/40 px-3 py-2.5 text-xs">
                  “Users enroll at the Windows sign-in” is off, so a local account DoubleCheck does not know yet cannot set up a second
                  factor. Where the policy asks everyone, it cannot sign in, and you cannot add it here either.
                </p>
              ),
            }}
          />
          <fieldset className="pt-2">
            <legend className="mb-1">The account managed by Windows LAPS</legend>
            <p className="mb-3 text-xs text-muted-foreground">
              The local administrator whose password LAPS rotates. Technicians share it, so it never gets a second factor of its own. This
              choice applies to it whatever you chose above.
            </p>
            <Choice value={s.laps_accounts} options={lapsAccounts} disabled={ro} onChange={(v) => set({ laps_accounts: v })} />
          </fieldset>
        </Group>

        <Group title="Enrollment" description="How users get their second factor.">
          <Toggle
            label="Users enroll at the Windows sign-in"
            hint="A user without a second factor sets one up right after entering the password."
            checked={s.self_enrollment}
            disabled={ro}
            onChange={(v) => set({ self_enrollment: v })}
          />
          <Toggle
            label="Limit how long users can put it off"
            hint={
              s.enrollment_limit.enabled
                ? "After that, “Set up later” is gone: a user without a second factor sets one up or signs out."
                : "Off: users can choose “Set up later” at every sign-in and keep working with their password alone."
            }
            checked={s.enrollment_limit.enabled}
            disabled={ro || !s.self_enrollment}
            onChange={(enabled) => set({ enrollment_limit: { ...s.enrollment_limit, enabled } })}
          />
          {s.enrollment_limit.enabled && (
            <div>
              <NumberField
                id="enroll-days"
                label="They can put it off for"
                suffix="days"
                value={s.enrollment_limit.days}
                min={0}
                max={365}
                disabled={ro || !s.self_enrollment}
                onChange={(days) => set({ enrollment_limit: { ...s.enrollment_limit, days } })}
              />
              <p className="mt-1 text-xs text-muted-foreground">
                Counted from the first sign-in that asks them while this is on. 0: they set it up at the next sign-in. Needs client 2.6.0 or
                later on the machines; older ones keep offering “Set up later”.
              </p>
            </div>
          )}
          <Toggle
            label="Users add more second factors themselves"
            hint="From the Start menu (DoubleCheck - Add a second factor), after entering a code of one they already have. Off: adding another one needs an enrollment code from an administrator."
            checked={s.self_service_methods}
            disabled={ro}
            onChange={(v) => set({ self_service_methods: v })}
          />
          <Toggle
            label="Accept domain and Entra ID accounts DoubleCheck does not know yet"
            hint="Off: only users added here or by directory sync can enroll. Local accounts cannot be added that way, so they follow “Local accounts” above."
            checked={s.auto_create_users}
            disabled={ro}
            onChange={(v) => set({ auto_create_users: v })}
          />
        </Group>

        <Group title="Wrong codes" description="Protects against guessing. Administrators can unlock a user at any time.">
          <NumberField id="lock-n" label="Lock the account after" suffix="attempts" value={s.lockout_threshold} min={1} max={100} disabled={ro} onChange={(v) => set({ lockout_threshold: v })} />
          <NumberField id="lock-m" label="Keep it locked for" suffix="minutes" value={s.lockout_minutes} min={1} max={10080} disabled={ro} onChange={(v) => set({ lockout_minutes: v })} />
        </Group>

        {meta.data?.mode === "single" && (
          <Group
            title="Microsoft MFA"
            description="Users who already have Microsoft MFA sign in with it instead of setting up another code. This needs an app registration in Entra ID, or a Network Policy Server with Microsoft's MFA extension."
          >
            <MicrosoftMfaFields readOnly={ro} />
          </Group>
        )}

        <Group title="Machines">
          <Toggle
            label="Keep clients up to date"
            hint={
              s.auto_update_clients
                ? "Machines install the client of this server's version by themselves. They never restart, and keep the old client if an update fails."
                : "Off: nothing installs by itself. Outdated machines are marked under Machines, where you can update them."
            }
            checked={s.auto_update_clients}
            disabled={ro}
            onChange={(v) => set({ auto_update_clients: v })}
          />
          <NumberField
            id="hb"
            label="Machines check in every"
            suffix="minutes"
            value={s.client_heartbeat_minutes}
            min={1}
            max={1440}
            disabled={ro}
            onChange={(v) => set({ client_heartbeat_minutes: v })}
          />
          <p className="text-xs text-muted-foreground">Machines look for an update then. They check in at most every 15 minutes.</p>
        </Group>

        {s.check_server_updates !== undefined && (
          <Group title="Server">
            <Toggle
              label={checkLabel}
              hint={checkHint}
              checked={s.check_server_updates}
              disabled={ro}
              onChange={(v) => set({ check_server_updates: v })}
            />
          </Group>
        )}
      </div>

      {canWrite && (
        <div className="sticky bottom-0 mt-4 flex items-center justify-end gap-3 border-t bg-background/90 py-3 backdrop-blur">
          {dirty && <span className="text-muted-foreground">You have unsaved changes.</span>}
          <Button variant="ghost" disabled={!dirty} onClick={() => setS(settings.data ?? null)}>
            Discard
          </Button>
          <Button disabled={!dirty || save.isPending} onClick={() => save.mutate(s)}>
            Save settings
          </Button>
        </div>
      )}
    </Page>
  )
}
