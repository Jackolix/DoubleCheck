import { useMutation, useQuery, useQueryClient } from "@tanstack/react-query"
import { useEffect, useState, type ReactNode } from "react"
import { toast } from "sonner"

import { api, call, errorMessage, type MethodType, type Settings } from "@/api/client"
import { ErrorNote, LoadingRows, Page } from "@/components/common"
import { Button } from "@/components/ui/button"
import { Checkbox } from "@/components/ui/checkbox"
import { Input } from "@/components/ui/input"
import { RadioGroup, RadioGroupItem } from "@/components/ui/radio-group"
import { Switch } from "@/components/ui/switch"
import { methodTypeName } from "@/lib/format"
import { useRole } from "@/lib/session"

function Group({ title, description, children }: { title: string; description?: string; children: ReactNode }) {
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

function Toggle({
  label,
  hint,
  checked,
  disabled,
  onChange,
}: {
  label: string
  hint?: string
  checked: boolean
  disabled?: boolean
  onChange: (v: boolean) => void
}) {
  return (
    <label className="flex items-start justify-between gap-6">
      <span>
        {label}
        {hint && <span className="block text-xs text-muted-foreground">{hint}</span>}
      </span>
      <Switch checked={checked} disabled={disabled} onCheckedChange={onChange} />
    </label>
  )
}

function NumberField({
  id,
  label,
  suffix,
  value,
  min,
  max,
  disabled,
  onChange,
}: {
  id: string
  label: string
  suffix: string
  value: number
  min: number
  max: number
  disabled?: boolean
  onChange: (v: number) => void
}) {
  return (
    <div className="flex items-center justify-between gap-6">
      <label htmlFor={id}>{label}</label>
      <span className="flex items-center gap-2">
        <Input
          id={id}
          type="number"
          min={min}
          max={max}
          disabled={disabled}
          value={value}
          onChange={(e) => onChange(Number(e.target.value))}
          className="w-24 bg-card text-right tabular-nums"
        />
        <span className="w-16 text-muted-foreground">{suffix}</span>
      </span>
    </div>
  )
}

const enforcement = [
  ["all_users", "Everyone", "Every Windows account needs a second factor. Accounts without one enroll at their next sign-in."],
  ["enrolled_only", "Enrolled users only", "Only accounts that already have a second factor are asked for it. Use this during a rollout."],
  ["disabled", "Nobody", "Sign-in works with the password alone. Use this only for troubleshooting."],
] as const

const localAccounts = [
  ["included", "Same as other accounts", "Each machine's local accounts are its own users: the administrator of PC01 enrolls on PC01 only."],
  ["password_only", "Password only", "Local accounts are never asked for a second factor, for example when they are LAPS-managed break-glass accounts."],
] as const

export function SettingsPage() {
  const qc = useQueryClient()
  const { canWrite, mode } = useRole()
  const settings = useQuery({ queryKey: ["settings"], queryFn: () => call(api.GET("/settings")) })
  const [s, setS] = useState<Settings | null>(null)
  useEffect(() => {
    if (settings.data) setS(settings.data)
  }, [settings.data])

  const save = useMutation({
    mutationFn: (body: Settings) => call(api.PUT("/settings", { body })),
    onSuccess: (d) => {
      qc.setQueryData(["settings"], d)
      toast.success("Settings saved")
    },
    onError: (e) => toast.error(errorMessage(e)),
  })

  if (settings.isPending || !s) return <Page title="Settings">{settings.error ? <ErrorNote error={settings.error} /> : <LoadingRows />}</Page>
  const dirty = JSON.stringify(s) !== JSON.stringify(settings.data)
  const set = (patch: Partial<Settings>) => setS({ ...s, ...patch })
  const toggleMethod = (m: MethodType, on: boolean) =>
    set({ allowed_methods: on ? [...s.allowed_methods, m] : s.allowed_methods.filter((x) => x !== m) })
  const ro = !canWrite

  return (
    <Page title="Settings" description="These rules apply to every protected machine. Machines pick up changes with their next request.">
      <div className="rounded-lg border bg-card px-6 py-6">
        <Group title="Who needs a second factor">
          <RadioGroup value={s.enforcement} onValueChange={(v) => set({ enforcement: v as Settings["enforcement"] })} className="gap-3" disabled={ro}>
            {enforcement.map(([v, l, hint]) => (
              <label key={v} className="flex items-start gap-3">
                <RadioGroupItem value={v} className="mt-0.5" />
                <span>
                  {l}
                  <span className="block text-xs text-muted-foreground">{hint}</span>
                </span>
              </label>
            ))}
          </RadioGroup>
          <fieldset className="pt-2">
            <legend className="mb-3">Local accounts</legend>
            <RadioGroup
              value={s.local_accounts}
              onValueChange={(v) => set({ local_accounts: v as Settings["local_accounts"] })}
              className="gap-3"
              disabled={ro}
            >
              {localAccounts.map(([v, l, hint]) => (
                <label key={v} className="flex items-start gap-3">
                  <RadioGroupItem value={v} className="mt-0.5" />
                  <span>
                    {l}
                    <span className="block text-xs text-muted-foreground">{hint}</span>
                  </span>
                </label>
              ))}
            </RadioGroup>
          </fieldset>
        </Group>

        <Group title="Enrollment" description="How users get their second factor.">
          <Toggle
            label="Users enroll at the Windows sign-in"
            hint="A user without a second factor sets one up right after entering the password. Adding another one later needs an enrollment code from an administrator."
            checked={s.self_enrollment}
            disabled={ro}
            onChange={(v) => set({ self_enrollment: v })}
          />
          <Toggle
            label="Accept Windows accounts DoubleCheck does not know yet"
            hint="Off: only users added here or by directory sync can enroll."
            checked={s.auto_create_users}
            disabled={ro}
            onChange={(v) => set({ auto_create_users: v })}
          />
          <fieldset className="space-y-2">
            <legend className="mb-2">Allowed second factors</legend>
            {(["totp", "yubikey_totp", "yubikey_hotp", "yubikey_otp"] as const).map((m) => (
              <label key={m} className="flex items-center gap-2">
                <Checkbox checked={s.allowed_methods.includes(m)} disabled={ro} onCheckedChange={(v) => toggleMethod(m, v === true)} />
                {methodTypeName(m)}
              </label>
            ))}
          </fieldset>
        </Group>

        <Group title="Wrong codes" description="Protects against guessing. Administrators can unlock a user at any time.">
          <NumberField id="lock-n" label="Lock the account after" suffix="attempts" value={s.lockout_threshold} min={1} max={100} disabled={ro} onChange={(v) => set({ lockout_threshold: v })} />
          <NumberField id="lock-m" label="Keep it locked for" suffix="minutes" value={s.lockout_minutes} min={1} max={10080} disabled={ro} onChange={(v) => set({ lockout_minutes: v })} />
        </Group>

        <Group
          title="Offline sign-in"
          description="Lets laptops check codes while they cannot reach this server. The machine keeps the user's secret, sealed on the device."
        >
          <Toggle
            label="Allow offline sign-in"
            hint="Only for authenticator apps and time-based YubiKey codes. Each machine gets the secret after the user's next successful online sign-in."
            checked={s.offline_login.enabled}
            disabled={ro}
            onChange={(v) => set({ offline_login: { ...s.offline_login, enabled: v } })}
          />
          <Toggle
            label="Only on machines with a TPM"
            hint="Without a TPM the secret is protected by Windows data protection, which a local administrator of that machine can read."
            checked={s.offline_login.require_tpm}
            disabled={ro || !s.offline_login.enabled}
            onChange={(v) => set({ offline_login: { ...s.offline_login, require_tpm: v } })}
          />
          <NumberField
            id="off-days"
            label="Stop working after"
            suffix="days offline"
            value={s.offline_login.max_days}
            min={0}
            max={365}
            disabled={ro || !s.offline_login.enabled}
            onChange={(v) => set({ offline_login: { ...s.offline_login, max_days: v } })}
          />
          <p className="text-xs text-muted-foreground">0 means no limit.</p>
        </Group>

        <Group title="Machines">
          {mode === "single" && (
            <Toggle
              label="Register machines without an enrollment token"
              hint="Any computer that can reach this server can register. Use enrollment tokens unless the server is only reachable from your network."
              checked={s.auto_registration}
              disabled={ro}
              onChange={(v) => set({ auto_registration: v })}
            />
          )}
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
        </Group>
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
