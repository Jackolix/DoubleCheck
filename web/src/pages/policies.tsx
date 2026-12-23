import { useMutation, useQuery, useQueryClient } from "@tanstack/react-query"
import { ArrowDown, ArrowUp, Plus, Search, Trash2, TriangleAlert, X } from "lucide-react"
import { useEffect, useState, type ReactNode } from "react"
import { Link } from "react-router"
import { toast } from "sonner"

import { api, call, errorMessage, type AskRule, type MethodType, type Policy, type Settings } from "@/api/client"
import { ErrorNote, LoadingRows, Page, Tag } from "@/components/common"
import { useConfirm } from "@/components/confirm"
import { Choice, NumberField, Toggle } from "@/components/settings-fields"
import { Button } from "@/components/ui/button"
import { Checkbox } from "@/components/ui/checkbox"
import { Input } from "@/components/ui/input"
import { Label } from "@/components/ui/label"
import { Select, SelectContent, SelectItem, SelectTrigger, SelectValue } from "@/components/ui/select"
import { Sheet, SheetContent, SheetDescription, SheetFooter, SheetHeader, SheetTitle } from "@/components/ui/sheet"
import { methodTypeName, plural } from "@/lib/format"
import { useRole } from "@/lib/session"

const enforcement = [
  ["all_users", "Everyone", "Every account needs a second factor. Accounts without one enroll at their next sign-in."],
  ["enrolled_only", "Enrolled users only", "Only accounts that already have a second factor are asked for it. Use this during a rollout."],
  ["disabled", "Nobody", "Sign-in works with the password alone."],
] as const

const unlock = [
  ["always", "Always ask"],
  ["after_minutes", "Ask after a set time"],
  ["never", "Don't ask"],
] as const

const enrolledTypes: MethodType[] = ["totp", "yubikey_totp", "yubikey_hotp", "yubikey_otp"]

/** The settings every policy consists of; the default policy is these fields of Settings. */
type Rules = Pick<Policy, "enforcement" | "allowed_methods" | "offline_login" | "at_computer" | "over_rdp">

function rulesOf(p: Rules): Rules {
  return {
    enforcement: p.enforcement,
    allowed_methods: p.allowed_methods,
    offline_login: p.offline_login,
    at_computer: p.at_computer,
    over_rdp: p.over_rdp,
  }
}

function askSummary(r: AskRule): string {
  if (!r.sign_in) return "password only"
  if (r.unlock.mode === "always") return "every sign-in and unlock"
  if (r.unlock.mode === "never") return "every sign-in, not at unlocking"
  return `every sign-in, unlocking after ${plural(r.unlock.minutes, "minute")}`
}

/** One line that says what a policy does. */
function summary(p: Rules): string {
  if (p.enforcement === "disabled" || (!p.at_computer.sign_in && !p.over_rdp.sign_in)) return "Nobody is asked for a second factor"
  const parts = [p.enforcement === "all_users" ? "Everyone is asked" : "Enrolled users are asked"]
  parts.push(enrolledTypes.every((m) => p.allowed_methods.includes(m)) && p.allowed_methods.length === enrolledTypes.length ? "any second factor" : p.allowed_methods.map(methodTypeName).join(", "))
  const [pc, rdp] = [askSummary(p.at_computer), askSummary(p.over_rdp)]
  if (pc === rdp) parts.push(p.at_computer.sign_in ? pc : "but only for the password")
  else parts.push(`at the computer: ${pc}`, `Remote Desktop: ${rdp}`)
  parts.push(
    p.offline_login.enabled
      ? p.offline_login.max_days
        ? `offline sign-in for ${plural(p.offline_login.max_days, "day")}`
        : "offline sign-in"
      : "no offline sign-in",
  )
  return parts.join(" · ")
}

function Block({ title, children }: { title: string; children: ReactNode }) {
  return (
    <fieldset className="space-y-3 border-t pt-5">
      <legend className="float-left mb-3 w-full font-semibold">{title}</legend>
      <div className="clear-both space-y-3">{children}</div>
    </fieldset>
  )
}

/** What an unlock does under a rule, as the end of a sentence about signing in. */
function unlockText(u: AskRule["unlock"]): string {
  if (u.mode === "always") return "asks at every sign-in and every unlock"
  if (u.mode === "never") return "asks at every sign-in. Unlocking needs only the password"
  return `asks at every sign-in. Unlocking needs only the password for ${plural(u.minutes, "minute")} after the last code, then the code again`
}

/** The rules for both places in plain sentences. */
function AskSummary({ rules }: { rules: Pick<Rules, "at_computer" | "over_rdp"> }) {
  const text = (r: AskRule) => (r.sign_in ? unlockText(r.unlock) : "needs only the password")
  const [pc, rdp] = [text(rules.at_computer), text(rules.over_rdp)]
  return (
    <div className="space-y-1 rounded-md border bg-muted/40 px-3 py-2.5 text-xs" aria-live="polite">
      {pc === rdp ? (
        <p>
          <strong>Everywhere:</strong> {pc}.
        </p>
      ) : (
        <>
          <p>
            <strong>At the computer:</strong> {pc}.
          </p>
          <p>
            <strong>Remote Desktop:</strong> {rdp}.
          </p>
        </>
      )}
    </div>
  )
}

/** When one place asks for the second factor. */
function AskFields({ id, title, rule, onChange }: { id: string; title: string; rule: AskRule; onChange: (r: AskRule) => void }) {
  return (
    <div className="space-y-3 rounded-md border px-3 py-3">
      <p className="font-medium">{title}</p>
      <div className="space-y-1.5">
        <Label htmlFor={`${id}-sign-in`}>Signing in</Label>
        <Select value={rule.sign_in ? "ask" : "skip"} onValueChange={(v) => onChange({ ...rule, sign_in: v === "ask" })}>
          <SelectTrigger id={`${id}-sign-in`} className="w-full bg-card">
            <SelectValue />
          </SelectTrigger>
          <SelectContent>
            <SelectItem value="ask">Ask</SelectItem>
            <SelectItem value="skip">Don't ask</SelectItem>
          </SelectContent>
        </Select>
      </div>
      <div className="space-y-1.5">
        <Label htmlFor={`${id}-unlock`}>Unlocking</Label>
        <Select
          value={rule.sign_in ? rule.unlock.mode : "never"}
          disabled={!rule.sign_in}
          onValueChange={(v) => onChange({ ...rule, unlock: { ...rule.unlock, mode: v as AskRule["unlock"]["mode"] } })}
        >
          <SelectTrigger id={`${id}-unlock`} className="w-full bg-card">
            <SelectValue />
          </SelectTrigger>
          <SelectContent>
            {unlock.map(([v, label]) => (
              <SelectItem key={v} value={v}>
                {label}
              </SelectItem>
            ))}
          </SelectContent>
        </Select>
      </div>
      {rule.sign_in && rule.unlock.mode === "after_minutes" && (
        <label className="flex flex-wrap items-center gap-2">
          <Input
            type="number"
            min={1}
            max={1440}
            required
            value={rule.unlock.minutes}
            onChange={(e) => onChange({ ...rule, unlock: { ...rule.unlock, minutes: Number(e.target.value) } })}
            className="w-20 bg-card text-right tabular-nums"
          />
          <span className="text-muted-foreground">min after last code</span>
        </label>
      )}
    </div>
  )
}

type Found = { id: string; name: string; description?: string }

/** Searches for things and lists the chosen ones as tags. */
function Picker({
  id,
  label,
  placeholder,
  empty,
  nothing,
  hint,
  chosen,
  search,
  onChange,
}: {
  id: string
  label: string
  placeholder: string
  empty: string
  nothing: string
  hint: ReactNode
  chosen: { id: string; name: string; gone?: boolean }[]
  search: (q: string) => Promise<Found[]>
  onChange: (ids: { id: string; name: string }[]) => void
}) {
  const [q, setQ] = useState("")
  const [dq, setDq] = useState("")
  useEffect(() => {
    const t = setTimeout(() => setDq(q.trim()), 300)
    return () => clearTimeout(t)
  }, [q])
  const found = useQuery({ queryKey: [id, dq], queryFn: () => search(dq), enabled: dq.length > 0, retry: false })
  const has = (x: string) => chosen.some((c) => c.id.toLowerCase() === x.toLowerCase())
  return (
    <div className="space-y-2">
      <Label htmlFor={id}>{label}</Label>
      <div className="flex flex-wrap gap-1.5">
        {chosen.length === 0 && <span className="text-muted-foreground">{empty}</span>}
        {chosen.map((c) => (
          <Tag key={c.id}>
            {c.name}
            {c.gone && <span className="font-normal">· removed</span>}
            <button type="button" onClick={() => onChange(chosen.filter((x) => x.id !== c.id))} aria-label={`Remove ${c.name}`}>
              <X className="size-3" />
            </button>
          </Tag>
        ))}
      </div>
      <div className="relative">
        <Search className="pointer-events-none absolute top-1/2 left-2.5 size-4 -translate-y-1/2 text-muted-foreground" />
        <Input id={id} className="pl-8" placeholder={placeholder} value={q} onChange={(e) => setQ(e.target.value)} />
      </div>
      {found.error && <ErrorNote error={found.error} />}
      {found.data && (
        <ul className="max-h-48 divide-y overflow-y-auto rounded-md border">
          {found.data.length === 0 && <li className="px-3 py-2 text-muted-foreground">{nothing}</li>}
          {found.data.map((f) => (
            <li key={f.id} className="flex items-center justify-between gap-2 px-3 py-1.5">
              <span className="min-w-0">
                {f.name}
                {f.description && <span className="block truncate text-xs text-muted-foreground">{f.description}</span>}
              </span>
              <Button type="button" size="sm" variant="ghost" disabled={has(f.id)} onClick={() => onChange([...chosen, { id: f.id, name: f.name }])}>
                {has(f.id) ? "Added" : "Add"}
              </Button>
            </li>
          ))}
        </ul>
      )}
      <p className="text-xs text-muted-foreground">{hint}</p>
    </div>
  )
}

/** Picks the directory groups a policy applies to. */
function GroupPicker({ groups, hasDirectory, onChange }: { groups: Policy["groups"]; hasDirectory: boolean; onChange: (g: Policy["groups"]) => void }) {
  if (!hasDirectory && groups.length === 0)
    return (
      <div className="space-y-2">
        <p className="font-medium">Users</p>
        <p className="text-muted-foreground">
          Every user. To choose groups of users, set up{" "}
          <Link to="/directory" className="text-foreground underline underline-offset-2">
            directory sync
          </Link>
          .
        </p>
      </div>
    )
  return (
    <Picker
      id="p-groups"
      label="Users"
      placeholder="Search directory groups"
      empty="Every user"
      nothing="No groups found."
      hint="Members of these groups. Nested groups count. Members are read at every directory sync."
      chosen={groups}
      search={async (q) =>
        (await call(api.GET("/directory/groups", { params: { query: { q } } }))).map((g) => ({ id: g.id, name: g.display_name, description: g.description }))
      }
      onChange={(next) => onChange(next.map(({ id, name }) => groups.find((g) => g.id === id) ?? { id, name }))}
    />
  )
}

/** Picks the machines a policy applies on. */
function MachinePicker({ machines, onChange }: { machines: Policy["machines"]; onChange: (m: Policy["machines"]) => void }) {
  return (
    <Picker
      id="p-machines"
      label="Machines"
      placeholder="Search machines"
      empty="Every machine"
      nothing="No machines found."
      hint="For example your terminal servers."
      chosen={machines.map((m) => ({ id: m.id, name: m.hostname, gone: m.removed }))}
      search={async (q) =>
        (await call(api.GET("/machines", { params: { query: { q, page_size: 50 } } }))).items.map((m) => ({
          id: m.id,
          name: m.hostname,
          description: m.ip_address,
        }))
      }
      onChange={(next) => onChange(next.map(({ id, name }) => machines.find((m) => m.id === id) ?? { id, hostname: name }))}
    />
  )
}

/** What is being edited: the default policy, an existing group policy, or a new one
 * (which may start with a different enforcement than the default policy's). */
type Editing = { kind: "default" } | { kind: "policy"; index: number } | { kind: "new"; enforcement?: Policy["enforcement"] }

/** Who follows the default policy besides the users no group policy matches. */
function othersOnDefault(settings: Settings): string {
  return settings.local_accounts === "included"
    ? "accounts DoubleCheck does not know yet and local accounts"
    : "accounts DoubleCheck does not know yet"
}

/** Under "Nobody" in the default policy: how to ask only the members of some groups. */
function OptInHint({ settings, hasDirectory, onAddPolicy }: { settings: Settings; hasDirectory: boolean; onAddPolicy?: () => void }) {
  return (
    <div className="space-y-2 rounded-md border bg-muted/40 px-3 py-2.5 text-xs">
      <p>
        To ask only some users, keep this and add a policy with <strong>Everyone</strong> for their directory groups. Everyone else
        signs in with the password alone, including {othersOnDefault(settings)}.
      </p>
      {hasDirectory ? (
        onAddPolicy && (
          <Button type="button" size="sm" variant="outline" onClick={onAddPolicy}>
            <Plus className="size-4" /> Save and add a group policy
          </Button>
        )
      ) : (
        <p className="text-muted-foreground">
          Group policies need{" "}
          <Link to="/directory" className="text-foreground underline underline-offset-2">
            directory sync
          </Link>
          .
        </p>
      )}
    </div>
  )
}

/** Shown above the list while the default policy asks nobody. */
function NobodyWarning({ settings }: { settings: Settings }) {
  const groupsAsk = settings.policies.some((p) => p.enforcement !== "disabled")
  return (
    <div role="alert" className="mb-4 flex gap-3 rounded-lg bg-locked-soft px-4 py-3">
      <TriangleAlert className="mt-0.5 size-4 shrink-0 text-locked" />
      <div className="space-y-1">
        <p className="font-semibold">
          {groupsAsk ? "Sign-ins that no policy above matches need no second factor" : "No account is asked for a second factor"}
        </p>
        <p className="text-muted-foreground">
          {groupsAsk
            ? `The default policy asks nobody. That covers everyone the policies above leave out, ${othersOnDefault(settings)}.`
            : "Sign-in works with the password alone on every protected machine. Change the default policy, or add a policy with Everyone for the groups or machines that should ask."}
        </p>
      </div>
    </div>
  )
}

function PolicyEditor({
  editing,
  settings,
  saving,
  hasDirectory,
  canWrite,
  onSave,
  onSaveAndAddPolicy,
  onClose,
}: {
  editing: Editing | null
  settings: Settings
  saving: boolean
  hasDirectory: boolean
  canWrite: boolean
  onSave: (next: Settings) => void
  onSaveAndAddPolicy: (next: Settings) => void
  onClose: () => void
}) {
  const [draft, setDraft] = useState<Policy | null>(null)
  useEffect(() => {
    if (!editing) return
    if (editing.kind === "policy") setDraft(settings.policies[editing.index])
    // A new policy starts from the default one: change what should differ.
    else {
      const rules = rulesOf(settings)
      if (editing.kind === "new" && editing.enforcement) rules.enforcement = editing.enforcement
      setDraft({ id: "", name: editing.kind === "default" ? "Default" : "", groups: [], machines: [], ...rules })
    }
  }, [editing]) // eslint-disable-line react-hooks/exhaustive-deps

  const microsoft = useQuery({ queryKey: ["microsoft-mfa"], queryFn: () => call(api.GET("/microsoft-mfa")) })
  const microsoftOn = microsoft.data?.enabled ?? false

  if (!editing || !draft) return null
  const isDefault = editing.kind === "default"
  const set = (patch: Partial<Policy>) => setDraft({ ...draft, ...patch })
  const toggleMethod = (m: MethodType, on: boolean) =>
    set({ allowed_methods: on ? [...draft.allowed_methods, m] : draft.allowed_methods.filter((x) => x !== m) })
  const incomplete = !isDefault && (!draft.name.trim() || draft.groups.length + draft.machines.length === 0)
  const save = () => {
    if (isDefault) onSave({ ...settings, ...rulesOf(draft) })
    else if (editing.kind === "new") onSave({ ...settings, policies: [...settings.policies, draft] })
    else onSave({ ...settings, policies: settings.policies.map((p, i) => (i === editing.index ? draft : p)) })
  }

  return (
    <Sheet open onOpenChange={(o) => !o && onClose()}>
      <SheetContent className="w-full gap-0 overflow-y-auto sm:max-w-xl">
        <SheetHeader>
          <SheetTitle>{isDefault ? "Default policy" : editing.kind === "new" ? "New policy" : draft.name}</SheetTitle>
          <SheetDescription>
            {isDefault
              ? "Applies to every sign-in that no other policy matches, including accounts DoubleCheck does not know yet."
              : "Choose users, machines, or both: then it applies to those users on those machines. If several policies match, the first one in the list applies."}
          </SheetDescription>
        </SheetHeader>

        <form
          id="policy"
          className="space-y-5 px-4 pb-4"
          onSubmit={(e) => {
            e.preventDefault()
            save()
          }}
        >
          {!isDefault && (
            <>
              <div className="space-y-1.5">
                <Label htmlFor="p-name">Name</Label>
                <Input id="p-name" value={draft.name} maxLength={128} onChange={(e) => set({ name: e.target.value })} placeholder="Terminal servers" autoFocus />
              </div>
              <Block title="Applies to">
                <GroupPicker groups={draft.groups} hasDirectory={hasDirectory} onChange={(groups) => set({ groups })} />
                <MachinePicker machines={draft.machines} onChange={(machines) => set({ machines })} />
              </Block>
            </>
          )}

          <Block title="Who needs a second factor">
            <Choice
              value={draft.enforcement}
              options={enforcement}
              onChange={(v) => set({ enforcement: v })}
              extra={
                isDefault
                  ? {
                      disabled: (
                        <OptInHint
                          settings={settings}
                          hasDirectory={hasDirectory}
                          onAddPolicy={canWrite && draft.allowed_methods.length > 0 && !saving ? () => onSaveAndAddPolicy({ ...settings, ...rulesOf(draft) }) : undefined}
                        />
                      ),
                    }
                  : undefined
              }
            />
          </Block>

          <Block title="Allowed second factors">
            {(microsoftOn || draft.allowed_methods.includes("microsoft") ? [...enrolledTypes, "microsoft" as const] : enrolledTypes).map((m) => (
              <label key={m} className="flex items-center gap-2">
                <Checkbox checked={draft.allowed_methods.includes(m)} onCheckedChange={(v) => toggleMethod(m, v === true)} />
                {methodTypeName(m)}
              </label>
            ))}
            {draft.allowed_methods.includes("microsoft") && (
              <p className="text-xs text-muted-foreground">
                {microsoft.data?.mode === "nps" ? "For Active Directory accounts only" : "Not for local accounts"}, and not while a machine is offline.{" "}
                {draft.enforcement === "enrolled_only" &&
                  "“Enrolled users only” does not count it: a user without another second factor is not asked at all. "}
                {draft.allowed_methods.length === 1 && (microsoft.data?.mode === "nps" ? "Local and Entra ID accounts" : "Local accounts") + " cannot sign in where nothing else is allowed."}
              </p>
            )}
          </Block>

          <Block title="When to ask for the code">
            <div className="grid gap-3 sm:grid-cols-2">
              <AskFields id="p-pc" title="At the computer" rule={draft.at_computer} onChange={(at_computer) => set({ at_computer })} />
              <AskFields id="p-rdp" title="Remote Desktop" rule={draft.over_rdp} onChange={(over_rdp) => set({ over_rdp })} />
            </div>
            <AskSummary rules={draft} />
            {!draft.at_computer.sign_in && (
              <div role="note" className="flex gap-3 rounded-md bg-locked-soft px-3 py-2.5 text-xs">
                <TriangleAlert className="mt-0.5 size-4 shrink-0 text-locked" />
                <p>
                  "At the computer" includes a virtual machine's console (Proxmox, Hyper-V, VMware) and remote control programs such as
                  TeamViewer. Whoever gets there needs only a Windows password. Machines with client 2.7.0 or older keep asking.
                </p>
              </div>
            )}
          </Block>

          <Block title="Offline sign-in">
            <Toggle
              label="Allow offline sign-in"
              hint="Laptops check codes while they cannot reach this server. Only for authenticator apps and time-based YubiKey codes."
              checked={draft.offline_login.enabled}
              onChange={(enabled) => set({ offline_login: { ...draft.offline_login, enabled } })}
            />
            <Toggle
              label="Only on machines with a TPM"
              hint="Without a TPM the secret is protected by Windows data protection, which a local administrator of that machine can read."
              checked={draft.offline_login.require_tpm}
              disabled={!draft.offline_login.enabled}
              onChange={(require_tpm) => set({ offline_login: { ...draft.offline_login, require_tpm } })}
            />
            <NumberField
              id="p-off-days"
              label="Stop working when offline for"
              suffix="days"
              value={draft.offline_login.max_days}
              min={0}
              max={365}
              disabled={!draft.offline_login.enabled}
              onChange={(max_days) => set({ offline_login: { ...draft.offline_login, max_days } })}
            />
            <p className="text-xs text-muted-foreground">0 means no limit.</p>
          </Block>
        </form>

        <SheetFooter className="sticky bottom-0 flex-row justify-end border-t bg-background">
          <Button variant="outline" onClick={onClose}>
            Cancel
          </Button>
          <Button type="submit" form="policy" disabled={saving || incomplete || draft.allowed_methods.length === 0}>
            Save policy
          </Button>
        </SheetFooter>
      </SheetContent>
    </Sheet>
  )
}

export function PoliciesPage() {
  const qc = useQueryClient()
  const { canWrite } = useRole()
  const [ask, confirmDialog] = useConfirm()
  const [editing, setEditing] = useState<Editing | null>(null)
  const settings = useQuery({ queryKey: ["settings"], queryFn: () => call(api.GET("/settings")) })
  const directory = useQuery({ queryKey: ["directory"], queryFn: () => call(api.GET("/directory")) })

  const save = useMutation({
    mutationFn: (body: Settings) => call(api.PUT("/settings", { body })),
    onSuccess: (d) => {
      qc.setQueryData(["settings"], d)
      qc.invalidateQueries({ queryKey: ["directory-runs"] })
      qc.invalidateQueries({ queryKey: ["user"] })
      setEditing(null)
      toast.success("Policies saved")
    },
    onError: (e) => toast.error(errorMessage(e)),
  })

  if (settings.isPending) return <Page title="Policies"><LoadingRows /></Page>
  if (settings.error) return <Page title="Policies"><ErrorNote error={settings.error} /></Page>
  const s = settings.data
  const hasDirectory = !!directory.data && directory.data.provider !== "none"
  const move = (i: number, by: number) => {
    const policies = [...s.policies]
    ;[policies[i], policies[i + by]] = [policies[i + by], policies[i]]
    save.mutate({ ...s, policies })
  }

  return (
    <Page
      title="Policies"
      description="A policy decides whether, where and how often the second factor is asked. Policies apply to groups of users, to machines, or to both; if several match, the first one in the list applies. Everything else follows the default policy."
      actions={
        canWrite && (
          <Button onClick={() => setEditing({ kind: "new" })}>
            <Plus className="size-4" /> Add policy
          </Button>
        )
      }
    >
      {s.enforcement === "disabled" && <NobodyWarning settings={s} />}
      <ol className="divide-y rounded-lg border bg-card">
        {s.policies.map((p, i) => (
          <li key={p.id} className="flex flex-wrap items-start gap-x-4 gap-y-2 px-5 py-4">
            <span className="mt-0.5 w-5 text-right text-muted-foreground tabular-nums">{i + 1}</span>
            <div className="min-w-0 flex-1 basis-64">
              <div className="flex flex-wrap items-center gap-1.5">
                <span className="mr-1 font-semibold">{p.name}</span>
                {p.groups.map((g) => (
                  <Tag key={g.id}>
                    {g.name}
                    <span className="font-normal">· {plural(g.member_count ?? 0, "user")}</span>
                  </Tag>
                ))}
                {p.groups.length > 0 && p.machines.length > 0 && <span className="text-muted-foreground">on</span>}
                {p.machines.slice(0, 5).map((m) => (
                  <Tag key={m.id}>
                    {m.hostname}
                    {m.removed && <span className="font-normal">· removed</span>}
                  </Tag>
                ))}
                {p.machines.length > 5 && <span className="text-muted-foreground">and {plural(p.machines.length - 5, "more machine")}</span>}
              </div>
              <p className="mt-1 text-muted-foreground">{summary(p)}</p>
            </div>
            {canWrite && (
              <div className="flex items-center gap-1">
                <Button variant="ghost" size="icon" className="size-8" disabled={i === 0 || save.isPending} onClick={() => move(i, -1)} aria-label={`Move ${p.name} up`}>
                  <ArrowUp className="size-4" />
                </Button>
                <Button
                  variant="ghost"
                  size="icon"
                  className="size-8"
                  disabled={i === s.policies.length - 1 || save.isPending}
                  onClick={() => move(i, 1)}
                  aria-label={`Move ${p.name} down`}
                >
                  <ArrowDown className="size-4" />
                </Button>
                <Button variant="outline" size="sm" onClick={() => setEditing({ kind: "policy", index: i })}>
                  Edit
                </Button>
                <Button
                  variant="ghost"
                  size="icon"
                  className="size-8"
                  aria-label={`Delete ${p.name}`}
                  onClick={async () => {
                    if (
                      await ask({
                        title: `Delete the policy ${p.name}?`,
                        body: "Its users follow the next policy that matches them, or the default policy.",
                        action: "Delete policy",
                        destructive: true,
                      })
                    )
                      save.mutate({ ...s, policies: s.policies.filter((_, j) => j !== i) })
                  }}
                >
                  <Trash2 className="size-4" />
                </Button>
              </div>
            )}
          </li>
        ))}
        <li className="flex flex-wrap items-start gap-x-4 gap-y-2 px-5 py-4">
          <span className="mt-0.5 w-5" />
          <div className="min-w-0 flex-1 basis-64">
            <div className="flex flex-wrap items-center gap-1.5">
              <span className="mr-1 font-semibold">Default</span>
              <Tag>{s.policies.length ? "Everyone else" : "Everyone"}</Tag>
            </div>
            <p className="mt-1 text-muted-foreground">{summary(s)}</p>
          </div>
          {canWrite && (
            <Button variant="outline" size="sm" onClick={() => setEditing({ kind: "default" })}>
              Edit
            </Button>
          )}
        </li>
      </ol>

      {directory.data && !hasDirectory && (
        <p className="mt-4 max-w-prose text-muted-foreground">
          To give a group of users its own policy, not only machines, set up{" "}
          <Link to="/directory" className="text-foreground underline underline-offset-2">
            directory sync
          </Link>{" "}
          first: users are chosen by their groups in Active Directory or Entra ID.
        </p>
      )}
      <p className="mt-4 max-w-prose text-muted-foreground">
        Local accounts, enrollment and lockout are the same for everyone; see{" "}
        <Link to="/settings" className="text-foreground underline underline-offset-2">
          Settings
        </Link>
        .
      </p>

      <PolicyEditor
        editing={editing}
        settings={s}
        saving={save.isPending}
        hasDirectory={hasDirectory}
        canWrite={canWrite}
        onSave={(next) => save.mutate(next)}
        onSaveAndAddPolicy={(next) => save.mutate(next, { onSuccess: () => setEditing({ kind: "new", enforcement: "all_users" }) })}
        onClose={() => setEditing(null)}
      />
      {confirmDialog}
    </Page>
  )
}
