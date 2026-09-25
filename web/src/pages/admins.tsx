import { useMutation, useQuery, useQueryClient } from "@tanstack/react-query"
import { MoreHorizontal, Plus } from "lucide-react"
import { useState } from "react"
import { toast } from "sonner"

import { api, call, errorMessage, type Admin } from "@/api/client"
import { ErrorNote, LoadingRows, Page, Tag } from "@/components/common"
import { useConfirm } from "@/components/confirm"
import { Button } from "@/components/ui/button"
import { Dialog, DialogContent, DialogDescription, DialogFooter, DialogHeader, DialogTitle } from "@/components/ui/dialog"
import { DropdownMenu, DropdownMenuContent, DropdownMenuItem, DropdownMenuSeparator, DropdownMenuTrigger } from "@/components/ui/dropdown-menu"
import { Input } from "@/components/ui/input"
import { Label } from "@/components/ui/label"
import { Select, SelectContent, SelectItem, SelectTrigger, SelectValue } from "@/components/ui/select"
import { Table, TableBody, TableCell, TableHead, TableHeader, TableRow } from "@/components/ui/table"
import { relative } from "@/lib/format"
import { useMe } from "@/lib/session"

type Role = "owner" | "admin" | "viewer"
const roles: [Role, string, string][] = [
  ["owner", "Owner", "Everything, including managing administrators."],
  ["admin", "Administrator", "Manages users, machines, tokens and settings."],
  ["viewer", "Viewer", "Can look at everything, change nothing. For help desks and auditors."],
]
const roleName = (r: string) => roles.find((x) => x[0] === r)?.[1] ?? "Platform admin"

export function AdminsPage({ platform }: { platform?: boolean }) {
  const qc = useQueryClient()
  const { data: me } = useMe()
  const [ask, confirmDialog] = useConfirm()
  const [adding, setAdding] = useState(false)
  const [resetFor, setResetFor] = useState<Admin | null>(null)
  const canManage = platform || me?.admin.role === "owner"
  const key = platform ? ["platform-admins"] : ["admins"]

  const admins = useQuery({
    queryKey: key,
    queryFn: () => (platform ? call(api.GET("/platform/admins")) : call(api.GET("/admins"))),
  })
  const onError = (e: unknown) => toast.error(errorMessage(e))
  const update = useMutation({
    mutationFn: ({ a, body }: { a: Admin; body: { role?: Role; disabled?: boolean; password?: string } }) =>
      call(api.PATCH("/admins/{adminId}", { params: { path: { adminId: a.id } }, body })),
    onSuccess: () => {
      qc.invalidateQueries({ queryKey: key })
      toast.success("Saved")
    },
    onError,
  })
  const remove = useMutation({
    mutationFn: (a: Admin) =>
      platform
        ? call(api.DELETE("/platform/admins/{adminId}", { params: { path: { adminId: a.id } } }))
        : call(api.DELETE("/admins/{adminId}", { params: { path: { adminId: a.id } } })),
    onSuccess: () => qc.invalidateQueries({ queryKey: key }),
    onError,
  })

  return (
    <Page
      title={platform ? "Platform admins" : "Administrators"}
      description={
        platform
          ? "People who create and manage tenants. They cannot see the users or machines of a tenant."
          : "People who can sign in to this console."
      }
      actions={
        canManage && (
          <Button onClick={() => setAdding(true)}>
            <Plus className="size-4" /> Add {platform ? "platform admin" : "administrator"}
          </Button>
        )
      }
    >
      {admins.isPending ? (
        <LoadingRows />
      ) : admins.error ? (
        <ErrorNote error={admins.error} />
      ) : (
        <div className="overflow-x-auto rounded-lg border bg-card">
          <Table>
            <TableHeader>
              <TableRow>
                <TableHead>Name</TableHead>
                <TableHead>Role</TableHead>
                <TableHead>Console two-factor</TableHead>
                <TableHead>Last sign-in</TableHead>
                <TableHead className="w-10" />
              </TableRow>
            </TableHeader>
            <TableBody>
              {admins.data.map((a) => {
                const self = a.id === me?.admin.id
                return (
                  <TableRow key={a.id}>
                    <TableCell>
                      <span className="font-medium">{a.name}</span>
                      {self && <span className="text-muted-foreground"> (you)</span>}
                      <div className="text-xs text-muted-foreground">{a.email}</div>
                    </TableCell>
                    <TableCell>{a.disabled ? <Tag>Disabled</Tag> : roleName(a.role)}</TableCell>
                    <TableCell>{a.mfa_enabled ? <Tag tone="ok">On</Tag> : <Tag tone="locked">Off</Tag>}</TableCell>
                    <TableCell className="text-muted-foreground">{relative(a.last_login_at)}</TableCell>
                    <TableCell>
                      {canManage && !self && (
                        <DropdownMenu>
                          <DropdownMenuTrigger asChild>
                            <Button variant="ghost" size="icon" className="size-8" aria-label={`Actions for ${a.name}`}>
                              <MoreHorizontal className="size-4" />
                            </Button>
                          </DropdownMenuTrigger>
                          <DropdownMenuContent align="end">
                            {!platform &&
                              roles
                                .filter(([r]) => r !== a.role)
                                .map(([r, l]) => (
                                  <DropdownMenuItem key={r} onSelect={() => update.mutate({ a, body: { role: r } })}>
                                    Make {l.toLowerCase()}
                                  </DropdownMenuItem>
                                ))}
                            {!platform && (
                              <>
                                <DropdownMenuItem onSelect={() => setResetFor(a)}>Set a new password</DropdownMenuItem>
                                <DropdownMenuItem onSelect={() => update.mutate({ a, body: { disabled: !a.disabled } })}>
                                  {a.disabled ? "Enable" : "Disable"}
                                </DropdownMenuItem>
                                <DropdownMenuSeparator />
                              </>
                            )}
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
      <AddAdminDialog platform={platform} open={adding} onOpenChange={setAdding} queryKey={key} />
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

function PasswordReset({ admin, onSubmit }: { admin: Admin | null; onSubmit: (p: string) => void }) {
  const [pw, setPw] = useState("")
  return (
    <DialogContent>
      <DialogHeader>
        <DialogTitle>New password for {admin?.name}</DialogTitle>
        <DialogDescription>They are signed out everywhere and use this password next time.</DialogDescription>
      </DialogHeader>
      <form
        id="reset-pw"
        onSubmit={(e) => {
          e.preventDefault()
          onSubmit(pw)
          setPw("")
        }}
      >
        <Label htmlFor="new-pw">Password</Label>
        <Input id="new-pw" type="password" minLength={12} required value={pw} onChange={(e) => setPw(e.target.value)} autoComplete="new-password" className="mt-1.5" />
        <p className="mt-1 text-xs text-muted-foreground">At least 12 characters.</p>
      </form>
      <DialogFooter>
        <Button type="submit" form="reset-pw">
          Set password
        </Button>
      </DialogFooter>
    </DialogContent>
  )
}

function AddAdminDialog({
  platform,
  open,
  onOpenChange,
  queryKey,
}: {
  platform?: boolean
  open: boolean
  onOpenChange: (o: boolean) => void
  queryKey: string[]
}) {
  const qc = useQueryClient()
  const [form, setForm] = useState({ name: "", email: "", password: "", role: "admin" as Role })
  const create = useMutation({
    mutationFn: () =>
      platform
        ? call(api.POST("/platform/admins", { body: { name: form.name, email: form.email, password: form.password } }))
        : call(api.POST("/admins", { body: form })),
    onSuccess: (a) => {
      qc.invalidateQueries({ queryKey })
      toast.success(`${a.name} can now sign in`)
      setForm({ name: "", email: "", password: "", role: "admin" })
      onOpenChange(false)
    },
    onError: (e) => toast.error(errorMessage(e)),
  })
  return (
    <Dialog open={open} onOpenChange={onOpenChange}>
      <DialogContent>
        <DialogHeader>
          <DialogTitle>Add {platform ? "platform admin" : "administrator"}</DialogTitle>
          <DialogDescription>Share the password over a separate channel. They can change it after signing in.</DialogDescription>
        </DialogHeader>
        <form
          id="add-admin"
          className="grid gap-4"
          onSubmit={(e) => {
            e.preventDefault()
            create.mutate()
          }}
        >
          <div className="grid gap-4 sm:grid-cols-2">
            <div className="space-y-1.5">
              <Label htmlFor="a-name">Name</Label>
              <Input id="a-name" required value={form.name} onChange={(e) => setForm({ ...form, name: e.target.value })} />
            </div>
            <div className="space-y-1.5">
              <Label htmlFor="a-email">Email</Label>
              <Input id="a-email" type="email" required value={form.email} onChange={(e) => setForm({ ...form, email: e.target.value })} />
            </div>
          </div>
          {!platform && (
            <div className="space-y-1.5">
              <Label>Role</Label>
              <Select value={form.role} onValueChange={(v) => setForm({ ...form, role: v as Role })}>
                <SelectTrigger className="w-full">
                  <SelectValue />
                </SelectTrigger>
                <SelectContent>
                  {roles.map(([r, l, hint]) => (
                    <SelectItem key={r} value={r}>
                      <span>
                        {l} <span className="text-muted-foreground">– {hint}</span>
                      </span>
                    </SelectItem>
                  ))}
                </SelectContent>
              </Select>
            </div>
          )}
          <div className="space-y-1.5">
            <Label htmlFor="a-pw">Initial password</Label>
            <Input id="a-pw" type="password" minLength={12} required value={form.password} onChange={(e) => setForm({ ...form, password: e.target.value })} autoComplete="new-password" />
          </div>
        </form>
        <DialogFooter>
          <Button variant="outline" onClick={() => onOpenChange(false)}>
            Cancel
          </Button>
          <Button type="submit" form="add-admin" disabled={create.isPending}>
            Add
          </Button>
        </DialogFooter>
      </DialogContent>
    </Dialog>
  )
}
