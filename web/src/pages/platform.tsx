import { useMutation, useQuery, useQueryClient } from "@tanstack/react-query"
import { Check, ChevronsUpDown, MoreHorizontal, Plus, X } from "lucide-react"
import { useRef, useState } from "react"
import { toast } from "sonner"

import { api, call, errorMessage, type Admin, type TenantSummary } from "@/api/client"
import { Empty, ErrorNote, LoadingRows, Page, SearchField, Tag, matches } from "@/components/common"
import { useConfirm } from "@/components/confirm"
import { ServerUpdateNotice, checkHint, checkLabel, useServerUpdate } from "@/components/server-update"
import { Toggle } from "@/components/settings-fields"
import { Button } from "@/components/ui/button"
import { Dialog, DialogContent, DialogDescription, DialogFooter, DialogHeader, DialogTitle } from "@/components/ui/dialog"
import { DropdownMenu, DropdownMenuContent, DropdownMenuItem, DropdownMenuSeparator, DropdownMenuTrigger } from "@/components/ui/dropdown-menu"
import { Input } from "@/components/ui/input"
import { Label } from "@/components/ui/label"
import { Popover, PopoverContent, PopoverTrigger } from "@/components/ui/popover"
import { Checkbox } from "@/components/ui/checkbox"
import { Select, SelectContent, SelectItem, SelectTrigger, SelectValue } from "@/components/ui/select"
import { Table, TableBody, TableCell, TableHead, TableHeader, TableRow } from "@/components/ui/table"
import { dateTime, relative } from "@/lib/format"
import { useMe, useMeta, useOpenTenant } from "@/lib/session"
import { PasswordReset } from "@/pages/admins"

export function TenantsPage() {
  const qc = useQueryClient()
  const [ask, confirmDialog] = useConfirm()
  const [adding, setAdding] = useState(false)
  const [q, setQ] = useState("")
  const [renaming, setRenaming] = useState<TenantSummary | null>(null)
  const meta = useMeta()
  const open = useOpenTenant()
  const tenants = useQuery({ queryKey: ["tenants"], queryFn: () => call(api.GET("/platform/tenants")) })
  const shown = (tenants.data ?? []).filter((t) => matches(q, t.name, t.slug))
  const invalidate = () => {
    qc.invalidateQueries({ queryKey: ["tenants"] })
    qc.invalidateQueries({ queryKey: ["me"] }) // the tenant switcher lists them
  }
  const onError = (e: unknown) => toast.error(errorMessage(e))
  const update = useMutation({
    mutationFn: ({ t, enabled }: { t: TenantSummary; enabled: boolean }) =>
      call(api.PATCH("/platform/tenants/{tenantId}", { params: { path: { tenantId: t.id } }, body: { enabled } })),
    onSuccess: invalidate,
    onError,
  })
  const remove = useMutation({
    mutationFn: (t: TenantSummary) => call(api.DELETE("/platform/tenants/{tenantId}", { params: { path: { tenantId: t.id } } })),
    onSuccess: invalidate,
    onError,
  })

  return (
    <Page
      title="Tenants"
      description="Each tenant is a customer organization with its own users, machines and settings. Open one to manage it, and choose under Administrators who else may."
      actions={
        <Button onClick={() => setAdding(true)}>
          <Plus className="size-4" /> Create tenant
        </Button>
      }
    >
      <ServerUpdateNotice />
      {tenants.isPending ? (
        <LoadingRows />
      ) : tenants.error ? (
        <ErrorNote error={tenants.error} />
      ) : tenants.data.length === 0 ? (
        <Empty title="No tenants yet" action={<Button onClick={() => setAdding(true)}>Create tenant</Button>}>
          A tenant is one organization. You can open it yourself, and give its own administrators access.
        </Empty>
      ) : (
        <>
          <SearchField className="mb-4" value={q} onChange={setQ} placeholder="Search name or short name" label="Search tenants" />
          {shown.length === 0 ? (
            <Empty title="No tenant matches">Search by the organization's name or its short name.</Empty>
          ) : (
            <div className="overflow-x-auto rounded-lg border bg-card">
              <Table>
                <TableHeader>
                  <TableRow>
                    <TableHead>Tenant</TableHead>
                    <TableHead>Status</TableHead>
                    <TableHead className="text-right">Users</TableHead>
                    <TableHead className="text-right">Machines</TableHead>
                    <TableHead>Created</TableHead>
                    <TableHead className="w-10" />
                    <TableHead className="w-10" />
                  </TableRow>
                </TableHeader>
                <TableBody>
                  {shown.map((t) => (
                    <TableRow key={t.id}>
                      <TableCell>
                        <span className="font-medium">{t.name}</span>
                        <div className="font-mono text-xs text-muted-foreground">
                          {meta.data?.base_domain ? `${t.slug}.${meta.data.base_domain}` : t.slug}
                        </div>
                      </TableCell>
                      <TableCell>{t.enabled ? <Tag tone="ok">Active</Tag> : <Tag tone="fail">Suspended</Tag>}</TableCell>
                      <TableCell className="text-right tabular-nums">{t.user_count}</TableCell>
                      <TableCell className="text-right tabular-nums">{t.machine_count}</TableCell>
                      <TableCell className="text-muted-foreground">{dateTime(t.created_at)}</TableCell>
                      <TableCell>
                        <Button variant="outline" size="sm" disabled={open.isPending} onClick={() => open.mutate(t.id)}>
                          Open
                        </Button>
                      </TableCell>
                      <TableCell>
                        <DropdownMenu>
                          <DropdownMenuTrigger asChild>
                            <Button variant="ghost" size="icon" className="size-8" aria-label={`Actions for ${t.name}`}>
                              <MoreHorizontal className="size-4" />
                            </Button>
                          </DropdownMenuTrigger>
                          <DropdownMenuContent align="end">
                            {t.kind === "customer" && (
                              <DropdownMenuItem onSelect={() => setRenaming(t)}>
                                {meta.data?.base_domain ? "Change subdomain" : "Change short name"}
                              </DropdownMenuItem>
                            )}
                            <DropdownMenuItem
                              onSelect={async () => {
                                if (
                                  !t.enabled ||
                                  (await ask({
                                    title: `Suspend ${t.name}?`,
                                    body: "Its administrators are signed out and its machines can no longer check second factors online.",
                                    action: "Suspend",
                                    destructive: true,
                                  }))
                                )
                                  update.mutate({ t, enabled: !t.enabled })
                              }}
                            >
                              {t.enabled ? "Suspend" : "Reactivate"}
                            </DropdownMenuItem>
                            {t.kind === "customer" && (
                              <>
                                <DropdownMenuSeparator />
                                <DropdownMenuItem
                                  variant="destructive"
                                  onSelect={async () => {
                                    if (
                                      await ask({
                                        title: `Delete ${t.name}?`,
                                        body: `All ${t.user_count} users, ${t.machine_count} machines, settings and the activity log of this tenant are deleted. This cannot be undone.`,
                                        action: "Delete tenant",
                                        destructive: true,
                                        typeToConfirm: t.slug,
                                      })
                                    )
                                      remove.mutate(t)
                                  }}
                                >
                                  Delete
                                </DropdownMenuItem>
                              </>
                            )}
                          </DropdownMenuContent>
                        </DropdownMenu>
                      </TableCell>
                    </TableRow>
                  ))}
                </TableBody>
              </Table>
            </div>
          )}
        </>
      )}
      <CreateTenantDialog open={adding} onOpenChange={setAdding} />
      {renaming && <SubdomainDialog tenant={renaming} onClose={() => setRenaming(null)} />}
      {confirmDialog}
    </Page>
  )
}

export function PlatformSettingsPage() {
  const qc = useQueryClient()
  const update = useServerUpdate()
  const save = useMutation({
    mutationFn: (check_enabled: boolean) => call(api.PUT("/platform/server-update", { body: { check_enabled } })),
    onSuccess: (d) => {
      qc.setQueryData(["server-update"], d)
      toast.success("Settings saved")
    },
    onError: (e) => toast.error(errorMessage(e)),
  })
  return (
    <Page title="Settings" description="For this server. Each tenant has its own settings in its console.">
      {update.isPending ? (
        <LoadingRows />
      ) : update.error ? (
        <ErrorNote error={update.error} />
      ) : (
        <div className="max-w-2xl rounded-lg border bg-card px-6 py-6">
          <Toggle
            label={checkLabel}
            hint={checkHint}
            checked={update.data.check_enabled}
            disabled={save.isPending}
            onChange={(v) => save.mutate(v)}
          />
        </div>
      )}
    </Page>
  )
}

const slugify = (s: string) =>
  s
    .toLowerCase()
    .normalize("NFKD")
    .replace(/[^a-z0-9]+/g, "-")
    .replace(/^-+|-+$/g, "")
    .slice(0, 32)

function CreateTenantDialog({ open, onOpenChange }: { open: boolean; onOpenChange: (o: boolean) => void }) {
  const qc = useQueryClient()
  const meta = useMeta()
  const blank = { name: "", slug: "", owner_name: "", owner_email: "", owner_password: "" }
  const [form, setForm] = useState(blank)
  // An existing account becomes owner as it is; only a new one needs a name
  // and password.
  const accounts = useQuery({ queryKey: ["platform-admins"], queryFn: () => call(api.GET("/platform/admins")), enabled: open })
  const existing = (accounts.data ?? []).find((a) => a.email.toLowerCase() === form.owner_email.trim().toLowerCase())
  const create = useMutation({
    mutationFn: () =>
      call(
        api.POST("/platform/tenants", {
          body: {
            name: form.name,
            slug: form.slug || undefined,
            owner_email: form.owner_email || undefined,
            owner_name: form.owner_email && !existing ? form.owner_name : undefined,
            owner_password: form.owner_email && !existing ? form.owner_password : undefined,
          },
        }),
      ),
    onSuccess: (t) => {
      qc.invalidateQueries({ queryKey: ["tenants"] })
      qc.invalidateQueries({ queryKey: ["me"] })
      qc.invalidateQueries({ queryKey: ["platform-admins"] })
      toast.success(`Created ${t.name}`)
      setForm(blank)
      onOpenChange(false)
    },
    onError: (e) => toast.error(errorMessage(e)),
  })
  const base = meta.data?.base_domain
  return (
    <Dialog open={open} onOpenChange={onOpenChange}>
      <DialogContent>
        <DialogHeader>
          <DialogTitle>Create tenant</DialogTitle>
          <DialogDescription>
            Platform administrators can open it right away. Give it an owner now, or give administrators access later.
          </DialogDescription>
        </DialogHeader>
        <form
          id="create-tenant"
          className="grid gap-4 sm:grid-cols-2"
          onSubmit={(e) => {
            e.preventDefault()
            create.mutate()
          }}
        >
          <div className="space-y-1.5">
            <Label htmlFor="t-name">Organization name</Label>
            <Input id="t-name" required value={form.name} onChange={(e) => setForm({ ...form, name: e.target.value })} />
          </div>
          <div className="space-y-1.5">
            <Label htmlFor="t-slug">
              Short name <span className="font-normal text-muted-foreground">(optional)</span>
            </Label>
            <Input
              id="t-slug"
              pattern="[a-z0-9](?:[a-z0-9\-]{0,38}[a-z0-9])?"
              value={form.slug}
              placeholder={slugify(form.name)}
              onChange={(e) => setForm({ ...form, slug: e.target.value.toLowerCase() })}
              className="font-mono"
            />
            <p className="text-xs text-muted-foreground">
              {base ? `Also its own address: ${form.slug || slugify(form.name) || "name"}.${base}` : "Made from the name if empty."}
            </p>
          </div>
          <fieldset className="grid gap-4 border-t pt-4 sm:col-span-2 sm:grid-cols-2">
            <legend className="sr-only">First owner</legend>
            <div className="space-y-1.5 sm:col-span-2">
              <Label htmlFor="t-email">
                Owner email <span className="font-normal text-muted-foreground">(optional)</span>
              </Label>
              <Input id="t-email" type="email" value={form.owner_email} onChange={(e) => setForm({ ...form, owner_email: e.target.value })} />
              {existing && (
                <p className="text-xs text-muted-foreground">
                  {existing.role === "platform_admin"
                    ? `${existing.name} is a platform administrator and can open every tenant already.`
                    : `${existing.name} has an account already and becomes owner with their own password.`}
                </p>
              )}
            </div>
            {form.owner_email && !existing && (
              <>
                <div className="space-y-1.5">
                  <Label htmlFor="t-owner">Owner name</Label>
                  <Input id="t-owner" required value={form.owner_name} onChange={(e) => setForm({ ...form, owner_name: e.target.value })} />
                </div>
                <div className="space-y-1.5">
                  <Label htmlFor="t-pw">Initial password</Label>
                  <Input id="t-pw" type="password" required minLength={12} value={form.owner_password} onChange={(e) => setForm({ ...form, owner_password: e.target.value })} autoComplete="new-password" />
                </div>
              </>
            )}
          </fieldset>
        </form>
        <DialogFooter>
          <Button variant="outline" onClick={() => onOpenChange(false)}>
            Cancel
          </Button>
          <Button type="submit" form="create-tenant" disabled={create.isPending}>
            Create tenant
          </Button>
        </DialogFooter>
      </DialogContent>
    </Dialog>
  )
}

/** Changes a tenant's short name, which is its subdomain under the base
 * domain. */
function SubdomainDialog({ tenant, onClose }: { tenant: TenantSummary; onClose: () => void }) {
  const qc = useQueryClient()
  const meta = useMeta()
  const [slug, setSlug] = useState(tenant.slug)
  const base = meta.data?.base_domain
  const save = useMutation({
    mutationFn: () => call(api.PATCH("/platform/tenants/{tenantId}", { params: { path: { tenantId: tenant.id } }, body: { slug } })),
    onSuccess: (t) => {
      qc.invalidateQueries({ queryKey: ["tenants"] })
      qc.invalidateQueries({ queryKey: ["me"] })
      qc.invalidateQueries({ queryKey: ["platform-admins"] })
      toast.success(base ? `${t.name} is now at ${t.slug}.${base}` : `Short name of ${t.name} changed`)
      onClose()
    },
    onError: (e) => toast.error(errorMessage(e)),
  })
  const changed = slug !== tenant.slug
  return (
    <Dialog open onOpenChange={(o) => !o && onClose()}>
      <DialogContent>
        <DialogHeader>
          <DialogTitle>{base ? `Subdomain of ${tenant.name}` : `Short name of ${tenant.name}`}</DialogTitle>
          <DialogDescription>
            {base
              ? "Its administrators can also sign in at this address. Installed clients are not affected."
              : "Administrators can name it when signing in. Set a base domain to give each tenant its own address."}
          </DialogDescription>
        </DialogHeader>
        <form
          id="tenant-slug"
          className="space-y-1.5"
          onSubmit={(e) => {
            e.preventDefault()
            save.mutate()
          }}
        >
          <Label htmlFor="t-new-slug">{base ? "Subdomain" : "Short name"}</Label>
          <div className="flex items-center gap-2">
            <Input
              id="t-new-slug"
              required
              autoFocus
              pattern="[a-z0-9](?:[a-z0-9\-]{0,38}[a-z0-9])?"
              title="Lowercase letters, digits and dashes"
              value={slug}
              onChange={(e) => setSlug(e.target.value.toLowerCase())}
              className="font-mono"
            />
            {base && <span className="shrink-0 font-mono text-sm text-muted-foreground">.{base}</span>}
          </div>
          {changed && base && (
            <p className="text-xs text-muted-foreground">{tenant.slug}.{base} stops working: tell its administrators the new address.</p>
          )}
        </form>
        <DialogFooter>
          <Button variant="outline" onClick={onClose}>
            Cancel
          </Button>
          <Button type="submit" form="tenant-slug" disabled={!changed || save.isPending}>
            Save
          </Button>
        </DialogFooter>
      </DialogContent>
    </Dialog>
  )
}

/** Picks one tenant to show its administrators, with a search for services
 * with many tenants. */
function TenantFilter({ tenants, value, onChange }: { tenants: TenantSummary[]; value: string; onChange: (id: string) => void }) {
  const [show, setShow] = useState(false)
  const [q, setQ] = useState("")
  const search = useRef<HTMLInputElement>(null)
  const list = useRef<HTMLUListElement>(null)
  const chosen = tenants.find((t) => t.id === value)
  const shown = tenants.filter((t) => matches(q, t.name, t.slug))
  const pick = (id: string) => {
    onChange(id)
    setShow(false)
  }
  const item =
    "flex w-full items-center gap-2 rounded-sm px-2 py-1.5 text-left text-sm outline-none hover:bg-accent focus-visible:bg-accent"
  return (
    <div className="flex items-center gap-1">
      <Popover
        open={show}
        onOpenChange={(o) => {
          setShow(o)
          setQ("")
        }}
      >
        <PopoverTrigger asChild>
          <Button variant="outline" className="w-56 justify-between font-normal" aria-label="Show the administrators of a tenant">
            <span className="truncate">{chosen ? chosen.name : "All tenants"}</span>
            <ChevronsUpDown className="size-4 shrink-0 text-muted-foreground" />
          </Button>
        </PopoverTrigger>
        <PopoverContent
          align="start"
          className="w-64 p-1"
          onOpenAutoFocus={(e) => {
            e.preventDefault()
            search.current?.focus()
          }}
          onKeyDown={(e) => {
            if (e.key !== "ArrowDown" && e.key !== "ArrowUp") return
            e.preventDefault()
            const items = [search.current, ...(list.current?.querySelectorAll<HTMLElement>("button") ?? [])].filter(
              (x): x is HTMLElement => !!x,
            )
            const i = items.indexOf(document.activeElement as HTMLElement)
            items[Math.max(0, Math.min(items.length - 1, i + (e.key === "ArrowDown" ? 1 : -1)))]?.focus()
          }}
        >
          <input
            ref={search}
            type="search"
            value={q}
            onChange={(e) => setQ(e.target.value)}
            onKeyDown={(e) => {
              if (e.key === "Enter" && q.trim() && shown.length > 0) {
                e.preventDefault()
                pick(shown[0].id)
              }
            }}
            placeholder="Search tenants"
            aria-label="Search tenants"
            className="mb-1 h-8 w-full rounded-sm border bg-transparent px-2 text-sm outline-none placeholder:text-muted-foreground focus-visible:ring-2 focus-visible:ring-ring"
          />
          <ul ref={list} className="max-h-[50svh] overflow-y-auto" aria-label="Tenants">
            {!q && (
              <li className="mb-1 border-b pb-1">
                <button className={item} onClick={() => pick("all")}>
                  All tenants
                  {value === "all" && <Check className="ml-auto size-4" />}
                </button>
              </li>
            )}
            {shown.length === 0 && <li className="px-2 py-1.5 text-sm text-muted-foreground">No tenant matches</li>}
            {shown.map((t) => (
              <li key={t.id}>
                <button className={item} onClick={() => pick(t.id)}>
                  <span className="min-w-0 flex-1 truncate">{t.name}</span>
                  {value === t.id && <Check className="size-4" />}
                </button>
              </li>
            ))}
          </ul>
        </PopoverContent>
      </Popover>
      {chosen && (
        <Button variant="ghost" size="icon" className="size-8" aria-label="Show all tenants" onClick={() => onChange("all")}>
          <X className="size-4" />
        </Button>
      )}
    </div>
  )
}

type TenantRole = "owner" | "admin" | "viewer"
const tenantRoles: [TenantRole, string][] = [
  ["owner", "Owner"],
  ["admin", "Administrator"],
  ["viewer", "Viewer"],
]
const tenantRoleName = (r: string) => tenantRoles.find((x) => x[0] === r)?.[1] ?? r

/** Every administrator account, and which tenants each may open. */
export function AccountsPage() {
  const qc = useQueryClient()
  const { data: me } = useMe()
  const [ask, confirmDialog] = useConfirm()
  const [editing, setEditing] = useState<Admin | "new" | null>(null)
  const [resetFor, setResetFor] = useState<Admin | null>(null)
  const [q, setQ] = useState("")
  const [tenant, setTenant] = useState("all")
  const accounts = useQuery({ queryKey: ["platform-admins"], queryFn: () => call(api.GET("/platform/admins")) })
  const tenants = useQuery({ queryKey: ["tenants"], queryFn: () => call(api.GET("/platform/tenants")) })
  // The tenant filter shows everyone who may open that tenant: platform
  // administrators always may. The search also finds tenant names.
  const shown = (accounts.data ?? []).filter(
    (a) =>
      (tenant === "all" || a.role === "platform_admin" || a.tenants?.some((t) => t.tenant_id === tenant)) &&
      matches(q, a.name, a.email, a.role === "platform_admin" ? "platform administrator" : "", ...(a.tenants ?? []).map((t) => t.name)),
  )
  const onError = (e: unknown) => toast.error(errorMessage(e))
  const update = useMutation({
    mutationFn: ({ a, body }: { a: Admin; body: { disabled?: boolean; password?: string } }) =>
      call(api.PATCH("/platform/admins/{adminId}", { params: { path: { adminId: a.id } }, body })),
    onSuccess: () => {
      qc.invalidateQueries({ queryKey: ["platform-admins"] })
      toast.success("Saved")
    },
    onError,
  })
  const remove = useMutation({
    mutationFn: (a: Admin) => call(api.DELETE("/platform/admins/{adminId}", { params: { path: { adminId: a.id } } })),
    onSuccess: () => qc.invalidateQueries({ queryKey: ["platform-admins"] }),
    onError,
  })
  return (
    <Page
      title="Administrators"
      description="Everyone who signs in to this console. Platform administrators manage tenants and may open every tenant; the others open the tenants you give them, with a role in each."
      actions={
        <Button onClick={() => setEditing("new")}>
          <Plus className="size-4" /> Add administrator
        </Button>
      }
    >
      {accounts.isPending ? (
        <LoadingRows />
      ) : accounts.error ? (
        <ErrorNote error={accounts.error} />
      ) : (
        <>
          <div className="mb-4 flex flex-wrap items-center gap-3">
            <SearchField value={q} onChange={setQ} placeholder="Search name, email or tenant" label="Search administrators" />
            <TenantFilter tenants={tenants.data ?? []} value={tenant} onChange={setTenant} />
          </div>
          {shown.length === 0 ? (
            <Empty title="No administrator matches">Search by name, email, or a tenant they may open.</Empty>
          ) : (
            <div className="overflow-x-auto rounded-lg border bg-card">
              <Table>
                <TableHeader>
                  <TableRow>
                    <TableHead>Name</TableHead>
                    <TableHead>Tenants</TableHead>
                    <TableHead>Console two-factor</TableHead>
                    <TableHead>Last sign-in</TableHead>
                    <TableHead className="w-10" />
                  </TableRow>
                </TableHeader>
                <TableBody>
                  {shown.map((a) => {
                    const self = a.id === me?.admin.id
                    return (
                      <TableRow key={a.id}>
                        <TableCell>
                          <span className="font-medium">{a.name}</span>
                          {self && <span className="text-muted-foreground"> (you)</span>}
                          <div className="text-xs text-muted-foreground">{a.email}</div>
                        </TableCell>
                        <TableCell>
                          {a.disabled ? (
                            <Tag>Disabled</Tag>
                          ) : a.primary ? (
                            <span title="The first platform administrator. Nobody can demote, disable or remove it, and only its owner changes its password.">
                              Main platform administrator, all tenants
                            </span>
                          ) : a.role === "platform_admin" ? (
                            <span>Platform administrator, all tenants</span>
                          ) : a.tenants?.length ? (
                            <span className="flex flex-wrap gap-1.5">
                              {a.tenants.map((t) => (
                                <Tag key={t.tenant_id}>
                                  {t.name} · {tenantRoleName(t.role).toLowerCase()}
                                </Tag>
                              ))}
                            </span>
                          ) : (
                            <span className="text-muted-foreground">None yet</span>
                          )}
                        </TableCell>
                        <TableCell>{a.mfa_enabled ? <Tag tone="ok">On</Tag> : <Tag tone="locked">Off</Tag>}</TableCell>
                        <TableCell className="text-muted-foreground">{relative(a.last_login_at)}</TableCell>
                        <TableCell>
                          {/* The main platform administrator is changed by itself only. */}
                          {!self && !a.primary && (
                            <DropdownMenu>
                              <DropdownMenuTrigger asChild>
                                <Button variant="ghost" size="icon" className="size-8" aria-label={`Actions for ${a.name}`}>
                                  <MoreHorizontal className="size-4" />
                                </Button>
                              </DropdownMenuTrigger>
                              <DropdownMenuContent align="end">
                                <DropdownMenuItem onSelect={() => setEditing(a)}>Change access</DropdownMenuItem>
                                <DropdownMenuItem onSelect={() => setResetFor(a)}>Set a new password</DropdownMenuItem>
                                <DropdownMenuItem onSelect={() => update.mutate({ a, body: { disabled: !a.disabled } })}>
                                  {a.disabled ? "Enable" : "Disable"}
                                </DropdownMenuItem>
                                <DropdownMenuSeparator />
                                <DropdownMenuItem
                                  variant="destructive"
                                  onSelect={async () => {
                                    if (
                                      await ask({
                                        title: `Remove ${a.name}?`,
                                        body: `${a.email} can no longer sign in to the console.`,
                                        action: "Remove",
                                        destructive: true,
                                      })
                                    )
                                      remove.mutate(a)
                                  }}
                                >
                                  Remove
                                </DropdownMenuItem>
                              </DropdownMenuContent>
                            </DropdownMenu>
                          )}
                        </TableCell>
                      </TableRow>
                    )
                  })}
                </TableBody>
              </Table>
            </div>
          )}
        </>
      )}
      {editing && <AccountDialog account={editing === "new" ? null : editing} onClose={() => setEditing(null)} />}
      <Dialog open={!!resetFor} onOpenChange={(o) => !o && setResetFor(null)}>
        <PasswordReset
          admin={resetFor}
          onSubmit={(password) => {
            update.mutate({ a: resetFor!, body: { password } })
            setResetFor(null)
          }}
        />
      </Dialog>
      {confirmDialog}
    </Page>
  )
}

/** Creates an account, or changes whether it is a platform administrator and
 * which tenants it may open. */
function AccountDialog({ account, onClose }: { account: Admin | null; onClose: () => void }) {
  const qc = useQueryClient()
  const tenants = useQuery({ queryKey: ["tenants"], queryFn: () => call(api.GET("/platform/tenants")) })
  const [form, setForm] = useState({ name: "", email: "", password: "" })
  const [platform, setPlatform] = useState(account?.role === "platform_admin")
  const [tq, setTq] = useState("")
  const [grants, setGrants] = useState<Record<string, TenantRole>>(
    Object.fromEntries((account?.tenants ?? []).map((t) => [t.tenant_id, t.role])),
  )
  const body = {
    platform_admin: platform,
    tenants: platform ? [] : Object.entries(grants).map(([tenant_id, role]) => ({ tenant_id, role })),
  }
  const save = useMutation({
    mutationFn: () =>
      account
        ? call(api.PATCH("/platform/admins/{adminId}", { params: { path: { adminId: account.id } }, body }))
        : call(api.POST("/platform/admins", { body: { ...form, ...body } })),
    onSuccess: (a) => {
      qc.invalidateQueries({ queryKey: ["platform-admins"] })
      toast.success(account ? "Saved" : `${a.name} can now sign in`)
      onClose()
    },
    onError: (e) => toast.error(errorMessage(e)),
  })
  return (
    <Dialog open onOpenChange={(o) => !o && onClose()}>
      <DialogContent className="sm:max-w-xl">
        <DialogHeader>
          <DialogTitle>{account ? `Access of ${account.name}` : "Add administrator"}</DialogTitle>
          <DialogDescription>
            {account
              ? "Changes apply at once, also to their open console."
              : "They sign in at this console's address. Share the password over a separate channel; they can change it after signing in."}
          </DialogDescription>
        </DialogHeader>
        <form
          id="account"
          className="grid gap-5"
          onSubmit={(e) => {
            e.preventDefault()
            save.mutate()
          }}
        >
          {!account && (
            <div className="grid gap-4 sm:grid-cols-2">
              <div className="space-y-1.5">
                <Label htmlFor="ac-name">Name</Label>
                <Input id="ac-name" required value={form.name} onChange={(e) => setForm({ ...form, name: e.target.value })} />
              </div>
              <div className="space-y-1.5">
                <Label htmlFor="ac-email">Email</Label>
                <Input id="ac-email" type="email" required value={form.email} onChange={(e) => setForm({ ...form, email: e.target.value })} />
              </div>
              <div className="space-y-1.5 sm:col-span-2">
                <Label htmlFor="ac-pw">Initial password</Label>
                <Input id="ac-pw" type="password" minLength={12} required value={form.password} onChange={(e) => setForm({ ...form, password: e.target.value })} autoComplete="new-password" />
              </div>
            </div>
          )}
          <Toggle
            label="Platform administrator"
            hint="Creates tenants, manages administrators and may open every tenant as its owner."
            checked={platform}
            onChange={setPlatform}
          />
          {!platform && (
            <fieldset className="space-y-2">
              <legend className="mb-2 font-medium">Tenants they may open</legend>
              {tenants.isPending ? (
                <LoadingRows />
              ) : tenants.error ? (
                <ErrorNote error={tenants.error} />
              ) : tenants.data.length === 0 ? (
                <p className="text-muted-foreground">No tenants yet.</p>
              ) : (
                <>
                  {tenants.data.length > 5 && (
                    <SearchField className="max-w-none" value={tq} onChange={setTq} placeholder="Search tenants" label="Search tenants" />
                  )}
                  <ul className="max-h-72 divide-y overflow-y-auto rounded-md border">
                    {/* Tenants with access stay listed, so they can be seen and taken away. */}
                    {tenants.data.filter((t) => grants[t.id] || matches(tq, t.name, t.slug)).map((t) => {
                      const role = grants[t.id]
                      return (
                        <li key={t.id} className="flex items-center gap-3 px-3 py-2">
                          <Checkbox
                            id={`g-${t.id}`}
                            checked={!!role}
                            onCheckedChange={(c) => {
                              const next = { ...grants }
                              if (c) next[t.id] = "admin"
                              else delete next[t.id]
                              setGrants(next)
                            }}
                          />
                          <label htmlFor={`g-${t.id}`} className="min-w-0 flex-1 truncate">
                            {t.name}
                          </label>
                          {role && (
                            <Select value={role} onValueChange={(v) => setGrants({ ...grants, [t.id]: v as TenantRole })}>
                              <SelectTrigger className="h-8 w-40" aria-label={`Role in ${t.name}`}>
                                <SelectValue />
                              </SelectTrigger>
                              <SelectContent>
                                {tenantRoles.map(([r, l]) => (
                                  <SelectItem key={r} value={r}>
                                    {l}
                                  </SelectItem>
                                ))}
                              </SelectContent>
                            </Select>
                          )}
                        </li>
                      )
                    })}
                  </ul>
                </>
              )}
            </fieldset>
          )}
        </form>
        <DialogFooter>
          <Button variant="outline" onClick={onClose}>
            Cancel
          </Button>
          <Button type="submit" form="account" disabled={save.isPending}>
            {account ? "Save" : "Add"}
          </Button>
        </DialogFooter>
      </DialogContent>
    </Dialog>
  )
}
