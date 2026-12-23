import { keepPreviousData, useMutation, useQuery, useQueryClient } from "@tanstack/react-query"
import { Plus, Search } from "lucide-react"
import { useEffect, useState } from "react"
import { useNavigate, useSearchParams } from "react-router"
import { toast } from "sonner"

import { api, call, errorMessage, type Schemas, type User } from "@/api/client"
import { Empty, ErrorNote, LoadingRows, Page, Pager, Tag } from "@/components/common"
import { Button } from "@/components/ui/button"
import { Checkbox } from "@/components/ui/checkbox"
import { Dialog, DialogContent, DialogDescription, DialogFooter, DialogHeader, DialogTitle } from "@/components/ui/dialog"
import { Input } from "@/components/ui/input"
import { Label } from "@/components/ui/label"
import { Select, SelectContent, SelectItem, SelectTrigger, SelectValue } from "@/components/ui/select"
import { Table, TableBody, TableCell, TableHead, TableHeader, TableRow } from "@/components/ui/table"
import { ToggleGroup, ToggleGroupItem } from "@/components/ui/toggle-group"
import { relative, userKey } from "@/lib/format"
import { useRole } from "@/lib/session"

const filters = [
  ["all", "All"],
  ["enrolled", "Enrolled"],
  ["not_enrolled", "Not enrolled"],
  ["locked", "Locked"],
  ["disabled", "Disabled"],
] as const
type Filter = (typeof filters)[number][0]

const accountTypes: { value: Schemas["AccountType"]; label: string }[] = [
  { value: "local", label: "Local" },
  { value: "domain", label: "Active Directory" },
  { value: "entra", label: "Entra ID" },
]

const sources: Record<string, string> = {
  manual: "Added by admin",
  workstation: "First sign-in",
  ldap: "Active Directory",
  entra: "Entra ID",
}

export function UserState({ u }: { u: User }) {
  if (!u.enabled) return <Tag>Disabled</Tag>
  if (u.locked_until) return <Tag tone="locked">Locked</Tag>
  if (u.mfa_exempt) return <Tag tone="brass">Exempt</Tag>
  if (!u.enrolled) return <Tag tone="fail">Not enrolled</Tag>
  return <Tag tone="ok">Enrolled</Tag>
}

function useDebounced<T>(v: T, ms = 250) {
  const [d, setD] = useState(v)
  useEffect(() => {
    const t = setTimeout(() => setD(v), ms)
    return () => clearTimeout(t)
  }, [v, ms])
  return d
}

export function UsersPage() {
  const [params, setParams] = useSearchParams()
  const navigate = useNavigate()
  const { canWrite } = useRole()
  const status = (params.get("status") as Filter) || "all"
  const accountType = accountTypes.find((t) => t.value === params.get("account_type"))?.value
  const filtered = status !== "all" || !!accountType
  const page = Number(params.get("page") || 1)
  const [q, setQ] = useState(params.get("q") || "")
  const dq = useDebounced(q)
  const [adding, setAdding] = useState(false)

  useEffect(() => {
    const p = new URLSearchParams(params)
    if (dq) p.set("q", dq)
    else p.delete("q")
    if (dq !== (params.get("q") || "")) {
      p.delete("page")
      setParams(p, { replace: true })
    }
  }, [dq]) // eslint-disable-line react-hooks/exhaustive-deps

  const users = useQuery({
    queryKey: ["users", { status, accountType, page, q: dq }],
    queryFn: () => call(api.GET("/users", { params: { query: { status, account_type: accountType, page, page_size: 50, q: dq || undefined } } })),
    placeholderData: keepPreviousData,
  })

  const setFilter = (key: "status" | "account_type", f: string) => {
    if (!f) return
    const p = new URLSearchParams(params)
    if (f === "all") p.delete(key)
    else p.set(key, f)
    p.delete("page")
    setParams(p)
  }

  return (
    <Page
      title="Users"
      description="Windows accounts known to DoubleCheck. New accounts appear when they first sign in on a protected machine or through directory sync."
      actions={
        canWrite && (
          <Button onClick={() => setAdding(true)}>
            <Plus className="size-4" /> Add user
          </Button>
        )
      }
    >
      <div className="mb-4 flex flex-wrap items-center gap-3">
        <div className="relative w-full max-w-xs">
          <Search className="pointer-events-none absolute top-1/2 left-2.5 size-4 -translate-y-1/2 text-muted-foreground" />
          <Input className="pl-8" placeholder="Search name, domain or email" value={q} onChange={(e) => setQ(e.target.value)} aria-label="Search users" />
        </div>
        <ToggleGroup type="single" value={status} onValueChange={(f) => setFilter("status", f)} variant="outline" size="sm" aria-label="Filter users">
          {filters.map(([v, l]) => (
            <ToggleGroupItem key={v} value={v} className="px-3">
              {l}
            </ToggleGroupItem>
          ))}
        </ToggleGroup>
        <Select value={accountType ?? "all"} onValueChange={(t) => setFilter("account_type", t)}>
          <SelectTrigger className="w-48 bg-card" aria-label="Account type">
            <SelectValue />
          </SelectTrigger>
          <SelectContent>
            <SelectItem value="all">All account types</SelectItem>
            {accountTypes.map((t) => (
              <SelectItem key={t.value} value={t.value}>
                {t.label}
              </SelectItem>
            ))}
          </SelectContent>
        </Select>
      </div>

      {users.isPending ? (
        <LoadingRows />
      ) : users.error ? (
        <ErrorNote error={users.error} />
      ) : users.data.items.length === 0 ? (
        <Empty title={dq || filtered ? "No users match" : "No users yet"}>
          {dq || filtered
            ? "Try a different search or filter."
            : "Users are added when they sign in on a machine with the DoubleCheck client, by directory sync, or by hand."}
        </Empty>
      ) : (
        <>
          <div className="overflow-x-auto rounded-lg border bg-card">
            <Table>
              <TableHeader>
                <TableRow>
                  <TableHead>User</TableHead>
                  <TableHead>Status</TableHead>
                  <TableHead className="text-right">Second factors</TableHead>
                  <TableHead>Last sign-in</TableHead>
                  <TableHead>Source</TableHead>
                </TableRow>
              </TableHeader>
              <TableBody>
                {users.data.items.map((u) => (
                  <TableRow key={u.id} className="cursor-pointer" onClick={() => navigate(`/users/${u.id}`)}>
                    <TableCell>
                      <a
                        href={`/users/${u.id}`}
                        onClick={(e) => {
                          e.preventDefault()
                          navigate(`/users/${u.id}`)
                        }}
                        className="font-medium hover:underline"
                      >
                        {userKey(u)}
                      </a>
                      {u.account_type === "local" && (
                        <span className="ml-2">
                          <Tag>Local</Tag>
                        </span>
                      )}
                      {u.display_name && <div className="text-xs text-muted-foreground">{u.display_name}</div>}
                    </TableCell>
                    <TableCell>
                      <UserState u={u} />
                    </TableCell>
                    <TableCell className="text-right tabular-nums">{u.method_count}</TableCell>
                    <TableCell className="text-muted-foreground">{relative(u.last_login_at)}</TableCell>
                    <TableCell className="text-muted-foreground">{sources[u.source] ?? u.source}</TableCell>
                  </TableRow>
                ))}
              </TableBody>
            </Table>
          </div>
          <Pager
            page={users.data.page}
            pageSize={users.data.page_size}
            total={users.data.total}
            onPage={(p) => {
              const np = new URLSearchParams(params)
              np.set("page", String(p))
              setParams(np)
            }}
          />
        </>
      )}
      <AddUserDialog open={adding} onOpenChange={setAdding} />
    </Page>
  )
}

function AddUserDialog({ open, onOpenChange }: { open: boolean; onOpenChange: (o: boolean) => void }) {
  const qc = useQueryClient()
  const navigate = useNavigate()
  const [form, setForm] = useState({ username: "", domain: "", display_name: "", email: "", mfa_exempt: false })
  const create = useMutation({
    mutationFn: () =>
      call(
        api.POST("/users", {
          body: {
            username: form.username.trim(),
            domain: form.domain.trim(),
            display_name: form.display_name || undefined,
            email: form.email || undefined,
            mfa_exempt: form.mfa_exempt,
          },
        }),
      ),
    onSuccess: (u) => {
      qc.invalidateQueries({ queryKey: ["users"] })
      toast.success(`Added ${userKey(u)}`)
      onOpenChange(false)
      navigate(`/users/${u.id}`)
    },
    onError: (e) => toast.error(errorMessage(e)),
  })
  return (
    <Dialog open={open} onOpenChange={onOpenChange}>
      <DialogContent>
        <DialogHeader>
          <DialogTitle>Add user</DialogTitle>
          <DialogDescription>
            For Active Directory and Entra ID accounts. Local accounts appear here on their own once they enroll at the Windows sign-in.
          </DialogDescription>
        </DialogHeader>
        <form
          id="add-user"
          className="grid gap-4 sm:grid-cols-2"
          onSubmit={(e) => {
            e.preventDefault()
            create.mutate()
          }}
        >
          <div className="space-y-1.5">
            <Label htmlFor="u-domain">Domain</Label>
            <Input id="u-domain" required placeholder="CORP" value={form.domain} onChange={(e) => setForm({ ...form, domain: e.target.value })} />
            <p className="text-xs text-muted-foreground">For Entra ID, the part after the @.</p>
          </div>
          <div className="space-y-1.5">
            <Label htmlFor="u-name">Username</Label>
            <Input id="u-name" required value={form.username} onChange={(e) => setForm({ ...form, username: e.target.value })} autoFocus />
          </div>
          <div className="space-y-1.5">
            <Label htmlFor="u-display">
              Display name <span className="font-normal text-muted-foreground">(optional)</span>
            </Label>
            <Input id="u-display" value={form.display_name} onChange={(e) => setForm({ ...form, display_name: e.target.value })} />
          </div>
          <div className="space-y-1.5">
            <Label htmlFor="u-email">
              Email <span className="font-normal text-muted-foreground">(optional)</span>
            </Label>
            <Input id="u-email" type="email" value={form.email} onChange={(e) => setForm({ ...form, email: e.target.value })} />
          </div>
          <label className="flex items-start gap-2 sm:col-span-2">
            <Checkbox checked={form.mfa_exempt} onCheckedChange={(v) => setForm({ ...form, mfa_exempt: v === true })} className="mt-0.5" />
            <span>
              Exempt from the second factor
              <span className="block text-xs text-muted-foreground">For break-glass and service accounts only.</span>
            </span>
          </label>
        </form>
        <DialogFooter>
          <Button variant="outline" onClick={() => onOpenChange(false)}>
            Cancel
          </Button>
          <Button type="submit" form="add-user" disabled={create.isPending}>
            Add user
          </Button>
        </DialogFooter>
      </DialogContent>
    </Dialog>
  )
}
