import { useMutation, useQuery, useQueryClient } from "@tanstack/react-query"
import { Loader2, RefreshCw, X } from "lucide-react"
import { useEffect, useState } from "react"
import { toast } from "sonner"

import { api, call, errorMessage, type DirectoryConfig, type DirectoryConfigInput, type Schemas } from "@/api/client"
import { ErrorNote, LoadingRows, Page, Section, Tag } from "@/components/common"
import { Button } from "@/components/ui/button"
import { Input } from "@/components/ui/input"
import { Label } from "@/components/ui/label"
import { RadioGroup, RadioGroupItem } from "@/components/ui/radio-group"
import { Switch } from "@/components/ui/switch"
import { Table, TableBody, TableCell, TableHead, TableHeader, TableRow } from "@/components/ui/table"
import { dateTime } from "@/lib/format"
import { useMeta, useRole } from "@/lib/session"

type Form = DirectoryConfigInput & { ldap: Schemas["LdapConfig"]; entra: Schemas["EntraConfig"] }

const emptyLdap: Schemas["LdapConfig"] = {
  url: "",
  bind_dn: "",
  base_dn: "",
  user_filter: "(&(objectCategory=person)(objectClass=user))",
  group_dn: "",
  domain: "",
  insecure_skip_verify: false,
}
const emptyEntra: Schemas["EntraConfig"] = { tenant_id: "", client_id: "", group_ids: [], domain: "" }

function toForm(c: DirectoryConfig): Form {
  return {
    provider: c.provider,
    enabled: c.enabled,
    interval_minutes: c.interval_minutes,
    disable_missing: c.disable_missing,
    ldap: { ...emptyLdap, ...c.ldap },
    entra: { ...emptyEntra, ...c.entra },
  }
}

function Field({ id, label, hint, children }: { id: string; label: string; hint?: string; children: React.ReactNode }) {
  return (
    <div className="space-y-1.5">
      <Label htmlFor={id}>{label}</Label>
      {children}
      {hint && <p className="text-xs text-muted-foreground">{hint}</p>}
    </div>
  )
}

export function DirectoryPage() {
  const qc = useQueryClient()
  const { canWrite } = useRole()
  const meta = useMeta()
  const ldapAvailable = meta.data?.features.directory_sync_ldap ?? true
  const config = useQuery({ queryKey: ["directory"], queryFn: () => call(api.GET("/directory")) })
  const runs = useQuery({
    queryKey: ["directory-runs"],
    queryFn: () => call(api.GET("/directory/runs", { params: { query: { limit: 10 } } })),
    refetchInterval: (q) => (q.state.data?.some((r) => r.status === "running") ? 3000 : false),
  })
  const [form, setForm] = useState<Form | null>(null)
  const [secret, setSecret] = useState("")
  const [groupQuery, setGroupQuery] = useState("")
  const [groupNames, setGroupNames] = useState<Record<string, string>>({})
  useEffect(() => {
    if (config.data) setForm(toForm(config.data))
  }, [config.data])

  const body = (): DirectoryConfigInput => ({
    ...form!,
    ldap: form!.provider === "ldap" ? { ...form!.ldap, group_dn: form!.ldap.group_dn || undefined } : undefined,
    entra: form!.provider === "entra" ? form!.entra : undefined,
    secret: secret || undefined,
  })
  const test = useMutation({
    mutationFn: () => call(api.POST("/directory/test", { body: body() })),
    onError: (e) => toast.error(errorMessage(e)),
  })
  const save = useMutation({
    mutationFn: () => call(api.PUT("/directory", { body: body() })),
    onSuccess: (c) => {
      qc.setQueryData(["directory"], c)
      setSecret("")
      toast.success("Directory settings saved")
    },
    onError: (e) => toast.error(errorMessage(e)),
  })
  const sync = useMutation({
    mutationFn: () => call(api.POST("/directory/sync")),
    onSuccess: () => {
      qc.invalidateQueries({ queryKey: ["directory-runs"] })
      toast.success("Sync started")
    },
    onError: (e) => toast.error(errorMessage(e)),
  })
  const groups = useMutation({
    mutationFn: () =>
      call(
        api.POST("/directory/entra/groups", {
          body: {
            query: groupQuery,
            tenant_id: form!.entra.tenant_id || undefined,
            client_id: form!.entra.client_id || undefined,
            client_secret: secret || undefined,
          },
        }),
      ),
    onError: (e) => toast.error(errorMessage(e)),
  })

  if (config.isPending || !form) return <Page title="Directory sync">{config.error ? <ErrorNote error={config.error} /> : <LoadingRows />}</Page>
  const c = config.data!
  const setLdap = (p: Partial<Schemas["LdapConfig"]>) => setForm({ ...form, ldap: { ...form.ldap, ...p } })
  const setEntra = (p: Partial<Schemas["EntraConfig"]>) => setForm({ ...form, entra: { ...form.entra, ...p } })
  const ro = !canWrite
  const secretLabel = form.provider === "ldap" ? "Bind password" : "Client secret"
  const secretHint = c.has_secret && c.provider === form.provider ? "Stored. Leave empty to keep it." : undefined

  return (
    <Page
      title="Directory sync"
      description="Keep DoubleCheck's user list in step with Active Directory or Entra ID. Synced users can be disabled here when they leave the directory."
      actions={
        canWrite &&
        c.provider !== "none" && (
          <Button variant="outline" onClick={() => sync.mutate()} disabled={sync.isPending || runs.data?.some((r) => r.status === "running")}>
            <RefreshCw className="size-4" /> Sync now
          </Button>
        )
      }
    >
      <div className="rounded-lg border bg-card p-6">
        <RadioGroup
          value={form.provider}
          onValueChange={(v) => setForm({ ...form, provider: v as Form["provider"] })}
          className="mb-6 grid gap-2 sm:grid-cols-3"
          disabled={ro}
        >
          {(
            [
              ["none", "No sync", "Users come from first sign-ins and manual entries."],
              ["ldap", "Active Directory", "On-premises domain over LDAPS."],
              ["entra", "Entra ID", "Microsoft Graph with an app registration."],
            ] as const
          )
            .filter(([v]) => v !== "ldap" || ldapAvailable)
            .map(([v, l, hint]) => (
              <label key={v} className="flex items-start gap-3 rounded-md border p-3 has-[:checked]:border-primary has-[:checked]:bg-accent">
                <RadioGroupItem value={v} className="mt-0.5" />
                <span>
                  {l}
                  <span className="block text-xs text-muted-foreground">{hint}</span>
                </span>
              </label>
            ))}
        </RadioGroup>

        {form.provider === "ldap" && (
          <div className="grid gap-4 md:grid-cols-2">
            <Field id="l-url" label="Server" hint="ldaps://host:636, or ldap://host:389 with StartTLS. Passwords are never sent unencrypted.">
              <Input id="l-url" value={form.ldap.url} disabled={ro} onChange={(e) => setLdap({ url: e.target.value })} placeholder="ldaps://dc01.corp.example.com:636" />
            </Field>
            <Field id="l-domain" label="Windows domain" hint="The NetBIOS name users sign in with. Taken from the base DN if empty.">
              <Input id="l-domain" value={form.ldap.domain} disabled={ro} onChange={(e) => setLdap({ domain: e.target.value })} placeholder="CORP" />
            </Field>
            <Field id="l-bind" label="Bind account">
              <Input id="l-bind" value={form.ldap.bind_dn} disabled={ro} onChange={(e) => setLdap({ bind_dn: e.target.value })} placeholder="CN=svc-doublecheck,OU=Service,DC=corp,DC=example,DC=com" />
            </Field>
            <Field id="l-secret" label={secretLabel} hint={secretHint}>
              <Input id="l-secret" type="password" value={secret} disabled={ro} onChange={(e) => setSecret(e.target.value)} autoComplete="new-password" />
            </Field>
            <Field id="l-base" label="Search base">
              <Input id="l-base" value={form.ldap.base_dn} disabled={ro} onChange={(e) => setLdap({ base_dn: e.target.value })} placeholder="DC=corp,DC=example,DC=com" />
            </Field>
            <Field id="l-group" label="Only members of group" hint="Distinguished name. Nested groups count. Leave empty for all users.">
              <Input id="l-group" value={form.ldap.group_dn ?? ""} disabled={ro} onChange={(e) => setLdap({ group_dn: e.target.value })} />
            </Field>
            <Field id="l-filter" label="User filter">
              <Input id="l-filter" value={form.ldap.user_filter} disabled={ro} onChange={(e) => setLdap({ user_filter: e.target.value })} className="font-mono text-xs" />
            </Field>
            <label className="flex items-start gap-3 self-end pb-2">
              <Switch checked={form.ldap.insecure_skip_verify} disabled={ro} onCheckedChange={(v) => setLdap({ insecure_skip_verify: v })} />
              <span>
                Skip certificate check
                <span className="block text-xs text-muted-foreground">Only for testing with a self-signed domain controller certificate.</span>
              </span>
            </label>
          </div>
        )}

        {form.provider === "entra" && (
          <div className="grid gap-4 md:grid-cols-2">
            <Field id="e-tenant" label="Directory (tenant) ID">
              <Input id="e-tenant" value={form.entra.tenant_id} disabled={ro} onChange={(e) => setEntra({ tenant_id: e.target.value })} className="font-mono" />
            </Field>
            <Field id="e-client" label="Application (client) ID" hint="The app registration needs User.Read.All and GroupMember.Read.All application permissions.">
              <Input id="e-client" value={form.entra.client_id} disabled={ro} onChange={(e) => setEntra({ client_id: e.target.value })} className="font-mono" />
            </Field>
            <Field id="e-secret" label={secretLabel} hint={secretHint}>
              <Input id="e-secret" type="password" value={secret} disabled={ro} onChange={(e) => setSecret(e.target.value)} autoComplete="new-password" />
            </Field>
            <Field id="e-domain" label="Windows domain" hint="Hybrid users keep their on-premises domain. Set this to force one domain for everyone.">
              <Input id="e-domain" value={form.entra.domain} disabled={ro} onChange={(e) => setEntra({ domain: e.target.value })} placeholder="From the user" />
            </Field>
            <div className="space-y-2 md:col-span-2">
              <Label htmlFor="e-groups">Only members of these groups</Label>
              <div className="flex flex-wrap gap-1.5">
                {form.entra.group_ids.length === 0 && <span className="text-muted-foreground">All users in the tenant.</span>}
                {form.entra.group_ids.map((g) => (
                  <Tag key={g}>
                    {groupNames[g] ?? <span className="font-mono">{g}</span>}
                    {!ro && (
                      <button onClick={() => setEntra({ group_ids: form.entra.group_ids.filter((x) => x !== g) })} aria-label="Remove group">
                        <X className="size-3" />
                      </button>
                    )}
                  </Tag>
                ))}
              </div>
              {!ro && (
                <div className="flex max-w-md gap-2">
                  <Input id="e-groups" placeholder="Group name starts with" value={groupQuery} onChange={(e) => setGroupQuery(e.target.value)} />
                  <Button type="button" variant="outline" onClick={() => groups.mutate()} disabled={groups.isPending}>
                    Search
                  </Button>
                </div>
              )}
              {groups.data && (
                <ul className="max-w-md divide-y rounded-md border">
                  {groups.data.length === 0 && <li className="px-3 py-2 text-muted-foreground">No groups found.</li>}
                  {groups.data.map((g) => (
                    <li key={g.id} className="flex items-center justify-between gap-2 px-3 py-2">
                      <span>{g.display_name}</span>
                      <Button
                        size="sm"
                        variant="ghost"
                        disabled={form.entra.group_ids.includes(g.id)}
                        onClick={() => {
                          setGroupNames({ ...groupNames, [g.id]: g.display_name })
                          setEntra({ group_ids: [...form.entra.group_ids, g.id] })
                        }}
                      >
                        Add
                      </Button>
                    </li>
                  ))}
                </ul>
              )}
            </div>
          </div>
        )}

        {form.provider !== "none" && (
          <div className="mt-6 grid gap-4 border-t pt-6 md:grid-cols-3">
            <label className="flex items-start gap-3">
              <Switch checked={form.enabled} disabled={ro} onCheckedChange={(v) => setForm({ ...form, enabled: v })} />
              <span>
                Sync automatically
                <span className="block text-xs text-muted-foreground">On a schedule, in the background.</span>
              </span>
            </label>
            <Field id="interval" label="Every (minutes)">
              <Input
                id="interval"
                type="number"
                min={15}
                max={10080}
                value={form.interval_minutes}
                disabled={ro}
                onChange={(e) => setForm({ ...form, interval_minutes: Number(e.target.value) })}
                className="w-28"
              />
            </Field>
            <label className="flex items-start gap-3">
              <Switch checked={form.disable_missing} disabled={ro} onCheckedChange={(v) => setForm({ ...form, disable_missing: v })} />
              <span>
                Disable users that leave the directory
                <span className="block text-xs text-muted-foreground">They can no longer pass the second factor.</span>
              </span>
            </label>
          </div>
        )}

        {canWrite && (
          <div className="mt-6 flex flex-wrap items-center gap-2">
            {form.provider !== "none" && (
              <Button variant="outline" onClick={() => test.mutate()} disabled={test.isPending}>
                {test.isPending && <Loader2 className="size-4 animate-spin" />} Test connection
              </Button>
            )}
            <Button onClick={() => save.mutate()} disabled={save.isPending}>
              Save
            </Button>
          </div>
        )}

        {test.data && (
          <div className={`mt-4 rounded-md border px-4 py-3 ${test.data.ok ? "border-ok/30 bg-ok-soft" : "border-fail/30 bg-fail-soft"}`} role="status">
            <p className="font-medium">{test.data.message}</p>
            {test.data.sample.length > 0 && (
              <ul className="mt-2 grid gap-x-6 text-xs sm:grid-cols-2">
                {test.data.sample.map((u) => (
                  <li key={u.domain + u.username} className="truncate">
                    <span className="font-mono">{u.domain ? `${u.domain}\\${u.username}` : u.username}</span>
                    {u.display_name && <span className="text-muted-foreground"> {u.display_name}</span>}
                  </li>
                ))}
              </ul>
            )}
          </div>
        )}
      </div>

      <Section title="Recent syncs" className="mt-8">
        {!runs.data?.length ? (
          <p className="text-muted-foreground">No sync has run yet.</p>
        ) : (
          <div className="overflow-x-auto rounded-lg border bg-card">
            <Table>
              <TableHeader>
                <TableRow>
                  <TableHead>Started</TableHead>
                  <TableHead>Result</TableHead>
                  <TableHead className="text-right">Added</TableHead>
                  <TableHead className="text-right">Updated</TableHead>
                  <TableHead className="text-right">Disabled</TableHead>
                  <TableHead>Problems</TableHead>
                </TableRow>
              </TableHeader>
              <TableBody>
                {runs.data.map((r) => (
                  <TableRow key={r.id}>
                    <TableCell>
                      {dateTime(r.started_at)}
                      <div className="text-xs text-muted-foreground">{r.trigger === "manual" ? "Started by hand" : "Scheduled"}</div>
                    </TableCell>
                    <TableCell>
                      {r.status === "running" ? <Tag tone="brass">Running</Tag> : r.status === "success" ? <Tag tone="ok">Done</Tag> : <Tag tone="fail">Failed</Tag>}
                    </TableCell>
                    <TableCell className="text-right tabular-nums">{r.created}</TableCell>
                    <TableCell className="text-right tabular-nums">{r.updated}</TableCell>
                    <TableCell className="text-right tabular-nums">{r.disabled}</TableCell>
                    <TableCell className="max-w-md text-xs text-muted-foreground">
                      {r.errors.length === 0 ? "None" : r.errors.slice(0, 3).join("; ") + (r.errors.length > 3 ? ` and ${r.errors.length - 3} more` : "")}
                    </TableCell>
                  </TableRow>
                ))}
              </TableBody>
            </Table>
          </div>
        )}
      </Section>
    </Page>
  )
}
