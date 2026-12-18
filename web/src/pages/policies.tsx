import { useMutation, useQuery, useQueryClient } from "@tanstack/react-query"
import { ArrowDown, ArrowUp, Plus, Search, Trash2, TriangleAlert, X } from "lucide-react"
import { useEffect, useState, type ReactNode } from "react"
import { Link } from "react-router"
import { toast } from "sonner"

import { api, call, errorMessage, type MethodType, type Policy, type Settings } from "@/api/client"
import { ErrorNote, LoadingRows, Page, Tag } from "@/components/common"
import { useConfirm } from "@/components/confirm"
import { Choice, NumberField, Toggle } from "@/components/settings-fields"
import { Button } from "@/components/ui/button"
import { Checkbox } from "@/components/ui/checkbox"
import { Input } from "@/components/ui/input"
import { Label } from "@/components/ui/label"
import { Sheet, SheetContent, SheetDescription, SheetFooter, SheetHeader, SheetTitle } from "@/components/ui/sheet"
import { methodTypeName, plural } from "@/lib/format"
import { useRole } from "@/lib/session"

const enforcement = [
  ["all_users", "Everyone", "Every account needs a second factor. Accounts without one enroll at their next sign-in."],
  ["enrolled_only", "Enrolled users only", "Only accounts that already have a second factor are asked for it. Use this during a rollout."],
  ["disabled", "Nobody", "Sign-in works with the password alone."],
] as const

const unlock = [
  ["always", "Every time", "Unlocking asks for the second factor, like signing in."],
  ["after_minutes", "After a while", "Unlocking asks again only when the last second factor on that machine is older than this."],
  ["never", "Never", "The password unlocks a session that was signed in with the second factor. Signing in always asks."],
] as const

const remoteDesktop = [
  ["same", "Like at the machine", "Remote Desktop sessions follow the unlock rule above."],
  ["always", "Always ask", "In a Remote Desktop session, unlocking always asks for the second factor."],
] as const

const methodTypes = ["totp", "yubikey_totp", "yubikey_hotp", "yubikey_otp"] as const

/** The settings every policy consists of; the default policy is these fields of Settings. */
type Rules = Pick<Policy, "enforcement" | "allowed_methods" | "offline_login" | "unlock" | "remote_desktop">

function rulesOf(p: Rules): Rules {
  return {
    enforcement: p.enforcement,
    allowed_methods: p.allowed_methods,
    offline_login: p.offline_login,
    unlock: p.unlock,
    remote_desktop: p.remote_desktop,
  }
}

/** One line that says what a policy does. */
function summary(p: Rules): string {
  if (p.enforcement === "disabled") return "Nobody is asked for a second factor"
  const parts = [p.enforcement === "all_users" ? "Everyone is asked" : "Enrolled users are asked"]
  parts.push(p.allowed_methods.length === methodTypes.length ? "any second factor" : p.allowed_methods.map(methodTypeName).join(", "))
  parts.push(
    p.unlock.mode === "always"
      ? "every unlock asks"
      : p.unlock.mode === "never"
        ? "unlocking does not ask"
        : `unlocking asks after ${plural(p.unlock.minutes, "minute")}`,
  )
  if (p.remote_desktop === "always" && p.unlock.mode !== "always") parts.push("Remote Desktop always asks")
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

/** Picks the directory groups a policy applies to. */
function GroupPicker({ groups, onChange }: { groups: Policy["groups"]; onChange: (g: Policy["groups"]) => void }) {
  const [q, setQ] = useState("")
  const [dq, setDq] = useState("")
  useEffect(() => {
    const t = setTimeout(() => setDq(q.trim()), 300)
    return () => clearTimeout(t)
  }, [q])
  const found = useQuery({
    queryKey: ["directory-groups", dq],
    queryFn: () => call(api.GET("/directory/groups", { params: { query: { q: dq } } })),
    enabled: dq.length > 0,
    retry: false,
  })
  const has = (id: string) => groups.some((g) => g.id.toLowerCase() === id.toLowerCase())
  return (
    <div className="space-y-2">
      <Label htmlFor="p-groups">Applies to the members of</Label>
      <div className="flex flex-wrap gap-1.5">
        {groups.length === 0 && <span className="text-muted-foreground">No group yet. Search for one below.</span>}
        {groups.map((g) => (
          <Tag key={g.id}>
            {g.name}
            <button type="button" onClick={() => onChange(groups.filter((x) => x.id !== g.id))} aria-label={`Remove ${g.name}`}>
              <X className="size-3" />
            </button>
          </Tag>
        ))}
      </div>
      <div className="relative">
        <Search className="pointer-events-none absolute top-1/2 left-2.5 size-4 -translate-y-1/2 text-muted-foreground" />
        <Input id="p-groups" className="pl-8" placeholder="Search directory groups" value={q} onChange={(e) => setQ(e.target.value)} />
      </div>
      {found.error && <ErrorNote error={found.error} />}
      {found.data && (
        <ul className="max-h-48 divide-y overflow-y-auto rounded-md border">
          {found.data.length === 0 && <li className="px-3 py-2 text-muted-foreground">No groups found.</li>}
          {found.data.map((g) => (
            <li key={g.id} className="flex items-center justify-between gap-2 px-3 py-1.5">
              <span className="min-w-0">
                {g.display_name}
                {g.description && <span className="block truncate text-xs text-muted-foreground">{g.description}</span>}
              </span>
              <Button
                type="button"
                size="sm"
                variant="ghost"
                disabled={has(g.id)}
                onClick={() => onChange([...groups, { id: g.id, name: g.display_name }])}
              >
                {has(g.id) ? "Added" : "Add"}
              </Button>
            </li>
          ))}
        </ul>
      )}
      <p className="text-xs text-muted-foreground">Nested groups count. Members are read at every directory sync.</p>
    </div>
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
          {groupsAsk ? "Accounts outside your group policies sign in without a second factor" : "No account is asked for a second factor"}
        </p>
        <p className="text-muted-foreground">
          {groupsAsk
            ? `The default policy asks nobody. That covers users in none of the groups above, ${othersOnDefault(settings)}. A user left out of a group is not asked either.`
            : "Sign-in works with the password alone on every protected machine. Change the default policy, or add a policy with Everyone for the groups that should be asked."}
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
      setDraft({ id: "", name: editing.kind === "default" ? "Default" : "", groups: [], ...rules })
    }
  }, [editing]) // eslint-disable-line react-hooks/exhaustive-deps

  if (!editing || !draft) return null
  const isDefault = editing.kind === "default"
  const set = (patch: Partial<Policy>) => setDraft({ ...draft, ...patch })
  const toggleMethod = (m: MethodType, on: boolean) =>
    set({ allowed_methods: on ? [...draft.allowed_methods, m] : draft.allowed_methods.filter((x) => x !== m) })
  const incomplete = !isDefault && (!draft.name.trim() || draft.groups.length === 0)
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
              ? "Applies to every account that no other policy matches, including accounts DoubleCheck does not know yet."
              : "Applies to the members of the groups below. If a user matches several policies, the first one in the list applies."}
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
                <Input id="p-name" value={draft.name} maxLength={128} onChange={(e) => set({ name: e.target.value })} placeholder="Administrators" autoFocus />
              </div>
              <GroupPicker groups={draft.groups} onChange={(groups) => set({ groups })} />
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
            {methodTypes.map((m) => (
              <label key={m} className="flex items-center gap-2">
                <Checkbox checked={draft.allowed_methods.includes(m)} onCheckedChange={(v) => toggleMethod(m, v === true)} />
                {methodTypeName(m)}
              </label>
            ))}
          </Block>

          <Block title="Unlocking">
            <Choice
              value={draft.unlock.mode}
              options={unlock}
              onChange={(mode) => set({ unlock: { ...draft.unlock, mode } })}
              extra={{
                after_minutes: (
                  <NumberField
                    id="p-unlock-min"
                    label="Ask again after"
                    suffix="minutes"
                    value={draft.unlock.minutes}
                    min={1}
                    max={1440}
                    onChange={(minutes) => set({ unlock: { ...draft.unlock, minutes } })}
                  />
                ),
              }}
            />
          </Block>

          <Block title="Remote Desktop">
            <Choice value={draft.remote_desktop} options={remoteDesktop} onChange={(v) => set({ remote_desktop: v })} />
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
      description="A policy decides whether, how and how often the second factor is asked. Policies apply to directory groups; if a user matches several, the first one in the list applies. Everyone else follows the default policy."
      actions={
        canWrite &&
        hasDirectory && (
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
          To give a group of users its own policy, set up{" "}
          <Link to="/directory" className="text-foreground underline underline-offset-2">
            directory sync
          </Link>{" "}
          first: policies apply to groups of Active Directory or Entra ID.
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
