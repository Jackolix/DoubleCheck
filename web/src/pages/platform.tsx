import { useMutation, useQuery, useQueryClient } from "@tanstack/react-query"
import { MoreHorizontal, Plus } from "lucide-react"
import { useState } from "react"
import { toast } from "sonner"

import { api, call, errorMessage, type TenantSummary } from "@/api/client"
import { Empty, ErrorNote, LoadingRows, Page, Tag } from "@/components/common"
import { useConfirm } from "@/components/confirm"
import { ServerUpdateNotice, checkHint, checkLabel, useServerUpdate } from "@/components/server-update"
import { Toggle } from "@/components/settings-fields"
import { Button } from "@/components/ui/button"
import { Dialog, DialogContent, DialogDescription, DialogFooter, DialogHeader, DialogTitle } from "@/components/ui/dialog"
import { DropdownMenu, DropdownMenuContent, DropdownMenuItem, DropdownMenuSeparator, DropdownMenuTrigger } from "@/components/ui/dropdown-menu"
import { Input } from "@/components/ui/input"
import { Label } from "@/components/ui/label"
import { Table, TableBody, TableCell, TableHead, TableHeader, TableRow } from "@/components/ui/table"
import { dateTime } from "@/lib/format"

export function TenantsPage() {
  const qc = useQueryClient()
  const [ask, confirmDialog] = useConfirm()
  const [adding, setAdding] = useState(false)
  const tenants = useQuery({ queryKey: ["tenants"], queryFn: () => call(api.GET("/platform/tenants")) })
  const onError = (e: unknown) => toast.error(errorMessage(e))
  const update = useMutation({
    mutationFn: ({ t, enabled }: { t: TenantSummary; enabled: boolean }) =>
      call(api.PATCH("/platform/tenants/{tenantId}", { params: { path: { tenantId: t.id } }, body: { enabled } })),
    onSuccess: () => qc.invalidateQueries({ queryKey: ["tenants"] }),
    onError,
  })
  const remove = useMutation({
    mutationFn: (t: TenantSummary) => call(api.DELETE("/platform/tenants/{tenantId}", { params: { path: { tenantId: t.id } } })),
    onSuccess: () => qc.invalidateQueries({ queryKey: ["tenants"] }),
    onError,
  })

  return (
    <Page
      title="Tenants"
      description="Each tenant is a customer organization with its own users, machines, settings and administrators. Its console is at its own subdomain."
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
          A tenant gets an owner account who then invites their own administrators.
        </Empty>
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
              </TableRow>
            </TableHeader>
            <TableBody>
              {tenants.data.map((t) => (
                <TableRow key={t.id}>
                  <TableCell>
                    <span className="font-medium">{t.name}</span>
                    <div className="font-mono text-xs text-muted-foreground">{t.slug}</div>
                  </TableCell>
                  <TableCell>{t.enabled ? <Tag tone="ok">Active</Tag> : <Tag tone="fail">Suspended</Tag>}</TableCell>
                  <TableCell className="text-right tabular-nums">{t.user_count}</TableCell>
                  <TableCell className="text-right tabular-nums">{t.machine_count}</TableCell>
                  <TableCell className="text-muted-foreground">{dateTime(t.created_at)}</TableCell>
                  <TableCell>
                    <DropdownMenu>
                      <DropdownMenuTrigger asChild>
                        <Button variant="ghost" size="icon" className="size-8" aria-label={`Actions for ${t.name}`}>
                          <MoreHorizontal className="size-4" />
                        </Button>
                      </DropdownMenuTrigger>
                      <DropdownMenuContent align="end">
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
      <CreateTenantDialog open={adding} onOpenChange={setAdding} />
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

function CreateTenantDialog({ open, onOpenChange }: { open: boolean; onOpenChange: (o: boolean) => void }) {
  const qc = useQueryClient()
  const blank = { name: "", slug: "", owner_name: "", owner_email: "", owner_password: "" }
  const [form, setForm] = useState(blank)
  const [slugTouched, setSlugTouched] = useState(false)
  const slugify = (s: string) =>
    s
      .toLowerCase()
      .normalize("NFKD")
      .replace(/[^a-z0-9]+/g, "-")
      .replace(/^-+|-+$/g, "")
      .slice(0, 40)
  const create = useMutation({
    mutationFn: () => call(api.POST("/platform/tenants", { body: form })),
    onSuccess: (t) => {
      qc.invalidateQueries({ queryKey: ["tenants"] })
      toast.success(`Created ${t.name}`)
      setForm(blank)
      setSlugTouched(false)
      onOpenChange(false)
    },
    onError: (e) => toast.error(errorMessage(e)),
  })
  return (
    <Dialog open={open} onOpenChange={onOpenChange}>
      <DialogContent>
        <DialogHeader>
          <DialogTitle>Create tenant</DialogTitle>
          <DialogDescription>The owner signs in at the tenant's subdomain and manages everything else.</DialogDescription>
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
            <Input
              id="t-name"
              required
              value={form.name}
              onChange={(e) => setForm({ ...form, name: e.target.value, slug: slugTouched ? form.slug : slugify(e.target.value) })}
            />
          </div>
          <div className="space-y-1.5">
            <Label htmlFor="t-slug">Short name</Label>
            <Input
              id="t-slug"
              required
              pattern="[a-z0-9](?:[a-z0-9-]{0,38}[a-z0-9])?"
              value={form.slug}
              onChange={(e) => {
                setSlugTouched(true)
                setForm({ ...form, slug: e.target.value.toLowerCase() })
              }}
              className="font-mono"
            />
            <p className="text-xs text-muted-foreground">Used in the subdomain and at sign-in.</p>
          </div>
          <div className="space-y-1.5">
            <Label htmlFor="t-owner">Owner name</Label>
            <Input id="t-owner" required value={form.owner_name} onChange={(e) => setForm({ ...form, owner_name: e.target.value })} />
          </div>
          <div className="space-y-1.5">
            <Label htmlFor="t-email">Owner email</Label>
            <Input id="t-email" type="email" required value={form.owner_email} onChange={(e) => setForm({ ...form, owner_email: e.target.value })} />
          </div>
          <div className="space-y-1.5 sm:col-span-2">
            <Label htmlFor="t-pw">Owner's initial password</Label>
            <Input id="t-pw" type="password" minLength={12} required value={form.owner_password} onChange={(e) => setForm({ ...form, owner_password: e.target.value })} autoComplete="new-password" />
          </div>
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
