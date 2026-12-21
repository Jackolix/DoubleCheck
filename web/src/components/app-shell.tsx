import { useMutation } from "@tanstack/react-query"
import {
  Activity,
  Building2,
  Check,
  ChevronsUpDown,
  FolderSync,
  KeyRound,
  LayoutDashboard,
  LogOut,
  Menu,
  Monitor,
  Moon,
  Settings,
  ShieldCheck,
  SlidersHorizontal,
  Sun,
  SunMoon,
  UserCog,
  Users,
} from "lucide-react"
import { useRef, useState, type ComponentType, type KeyboardEvent } from "react"
import { NavLink, Outlet, useNavigate } from "react-router"

import { api, call } from "@/api/client"
import { ClockWarning } from "@/components/clock-warning"
import { matches } from "@/components/common"
import { Logo } from "@/components/double-check"
import { Button } from "@/components/ui/button"
import {
  DropdownMenu,
  DropdownMenuContent,
  DropdownMenuItem,
  DropdownMenuLabel,
  DropdownMenuRadioGroup,
  DropdownMenuRadioItem,
  DropdownMenuSeparator,
  DropdownMenuTrigger,
} from "@/components/ui/dropdown-menu"
import { Popover, PopoverContent, PopoverTrigger } from "@/components/ui/popover"
import { Sheet, SheetContent, SheetTitle, SheetTrigger } from "@/components/ui/sheet"
import { useMe, useOpenTenant, useSignedOut } from "@/lib/session"
import { useTheme } from "@/lib/theme"
import { cn } from "@/lib/utils"

interface NavItem {
  to: string
  label: string
  icon: ComponentType<{ className?: string }>
  end?: boolean
}

const tenantNav: NavItem[] = [
  { to: "/", label: "Overview", icon: LayoutDashboard, end: true },
  { to: "/users", label: "Users", icon: Users },
  { to: "/machines", label: "Machines", icon: Monitor },
  { to: "/enrollment-tokens", label: "Enrollment tokens", icon: KeyRound },
  { to: "/activity", label: "Activity", icon: Activity },
  { to: "/directory", label: "Directory sync", icon: FolderSync },
  { to: "/policies", label: "Policies", icon: SlidersHorizontal },
  { to: "/settings", label: "Settings", icon: Settings },
  { to: "/admins", label: "Administrators", icon: UserCog },
]

const platformNav: NavItem[] = [
  { to: "/platform", label: "Tenants", icon: Building2, end: true },
  { to: "/platform/admins", label: "Administrators", icon: ShieldCheck },
  { to: "/platform/settings", label: "Settings", icon: Settings },
]

const chooserNav: NavItem[] = [{ to: "/choose", label: "Tenants", icon: Building2, end: true }]

export type ShellKind = "tenant" | "platform" | "chooser"

function Nav({ items, onNavigate }: { items: NavItem[]; onNavigate?: () => void }) {
  return (
    <nav className="flex flex-col gap-0.5 px-3" aria-label="Main">
      {items.map(({ to, label, icon: Icon, end }) => (
        <NavLink
          key={to}
          to={to}
          end={end}
          onClick={onNavigate}
          className={({ isActive }) =>
            cn(
              "relative flex items-center gap-3 rounded-md px-3 py-2 text-sidebar-foreground transition-colors hover:bg-sidebar-accent",
              "focus-visible:outline-brass",
              isActive &&
                "bg-sidebar-accent font-semibold text-white before:absolute before:inset-y-1.5 before:left-0 before:w-[3px] before:rounded-full before:bg-brass",
            )
          }
        >
          <Icon className="size-4 shrink-0 opacity-90" />
          {label}
        </NavLink>
      ))}
    </nav>
  )
}

function AccountMenu() {
  const { data: me } = useMe()
  const { theme, setTheme } = useTheme()
  const navigate = useNavigate()
  const signedOut = useSignedOut()
  const logout = useMutation({
    mutationFn: () => call(api.POST("/auth/logout")),
    onSettled: () => {
      signedOut()
      navigate("/login")
    },
  })
  if (!me) return null
  const account =
    me.tenant.kind !== "platform" ? "/account" : me.admin.role === "platform_admin" ? "/platform/account" : "/choose/account"
  const roleLabel =
    me.mode === "multi" && me.tenant.kind !== "platform"
      ? `${me.role} of ${me.tenant.name}`
      : me.admin.role === "member"
        ? "administrator"
        : me.role.replace("_", " ")
  return (
    <DropdownMenu>
      <DropdownMenuTrigger asChild>
        <button className="flex w-full items-center gap-3 rounded-md px-3 py-2 text-left text-sidebar-foreground hover:bg-sidebar-accent focus-visible:outline-brass">
          <span className="grid size-8 shrink-0 place-items-center rounded-full bg-sidebar-accent font-semibold text-white">
            {(me.admin.name || me.admin.email).slice(0, 1).toUpperCase()}
          </span>
          <span className="min-w-0">
            <span className="block truncate font-medium text-white">{me.admin.name}</span>
            <span className="block truncate text-xs text-sidebar-muted">{me.admin.email}</span>
          </span>
        </button>
      </DropdownMenuTrigger>
      <DropdownMenuContent side="top" align="start" className="w-60">
        <DropdownMenuLabel className="font-normal text-muted-foreground">
          Signed in as {roleLabel}
        </DropdownMenuLabel>
        <DropdownMenuItem onSelect={() => navigate(account)}>
          <UserCog className="size-4" /> Account and sign-in
        </DropdownMenuItem>
        <DropdownMenuSeparator />
        <DropdownMenuLabel className="font-normal text-muted-foreground">Appearance</DropdownMenuLabel>
        <DropdownMenuRadioGroup value={theme} onValueChange={(v) => setTheme(v as typeof theme)}>
          <DropdownMenuRadioItem value="light">
            <Sun className="size-4" /> Light
          </DropdownMenuRadioItem>
          <DropdownMenuRadioItem value="dark">
            <Moon className="size-4" /> Dark
          </DropdownMenuRadioItem>
          <DropdownMenuRadioItem value="system">
            <SunMoon className="size-4" /> Match Windows
          </DropdownMenuRadioItem>
        </DropdownMenuRadioGroup>
        <DropdownMenuSeparator />
        <DropdownMenuItem onSelect={() => logout.mutate()}>
          <LogOut className="size-4" /> Sign out
        </DropdownMenuItem>
      </DropdownMenuContent>
    </DropdownMenu>
  )
}

/** The name under the logo; in multi mode it opens another tenant, with a
 * search for services with many tenants. */
function TenantSwitcher() {
  const { data: me } = useMe()
  const open = useOpenTenant()
  const [show, setShow] = useState(false)
  const [q, setQ] = useState("")
  const search = useRef<HTMLInputElement>(null)
  const list = useRef<HTMLUListElement>(null)
  if (!me) return null
  const isPlatform = me.admin.role === "platform_admin"
  const current = me.tenant.kind === "platform" ? (isPlatform ? "Platform" : "No tenant open") : me.tenant.name
  const header = (
    <>
      <Logo />
      <div className="min-w-0 flex-1 text-left">
        <div className="text-base leading-tight font-semibold">DoubleCheck</div>
        {(me.mode === "multi" || me.tenant.name !== "DoubleCheck") && (
          <div className="truncate text-xs text-sidebar-muted">{current}</div>
        )}
      </div>
    </>
  )
  if (me.mode !== "multi" || (!isPlatform && me.tenants.length <= 1 && me.tenant.kind !== "platform")) {
    return <div className="flex items-center gap-2.5 px-6 pt-6 pb-5 text-white">{header}</div>
  }
  const choices = me.tenants.filter((t) => matches(q, t.name, t.slug))
  const choose = (id: string | null) => {
    setShow(false)
    open.mutate(id)
  }
  // Up and down move between the search and the entries, as in a menu.
  const move = (e: KeyboardEvent<HTMLElement>) => {
    if (e.key !== "ArrowDown" && e.key !== "ArrowUp") return
    e.preventDefault()
    const items = [search.current, ...(list.current?.querySelectorAll<HTMLElement>("button:not(:disabled)") ?? [])].filter(
      (x): x is HTMLElement => !!x,
    )
    const i = items.indexOf(document.activeElement as HTMLElement)
    items[Math.max(0, Math.min(items.length - 1, i + (e.key === "ArrowDown" ? 1 : -1)))]?.focus()
  }
  const item = "flex w-full items-center gap-2 rounded-sm px-2 py-1.5 text-left text-sm outline-none hover:bg-accent focus-visible:bg-accent disabled:pointer-events-none disabled:opacity-50"
  return (
    <div className="px-3 pt-4 pb-3">
      <Popover
        open={show}
        onOpenChange={(o) => {
          setShow(o)
          setQ("")
        }}
      >
        <PopoverTrigger asChild>
          <button
            className="flex w-full items-center gap-2.5 rounded-md px-3 py-2 text-white hover:bg-sidebar-accent focus-visible:outline-brass"
            aria-label={`Open another tenant (now: ${current})`}
          >
            {header}
            <ChevronsUpDown className="size-4 shrink-0 text-sidebar-muted" />
          </button>
        </PopoverTrigger>
        <PopoverContent
          align="start"
          className="w-64 p-1"
          onOpenAutoFocus={(e) => {
            e.preventDefault()
            search.current?.focus()
          }}
          onKeyDown={move}
        >
          {me.tenants.length > 1 && (
            <input
              ref={search}
              type="search"
              value={q}
              onChange={(e) => setQ(e.target.value)}
              onKeyDown={(e) => {
                if (e.key === "Enter" && q.trim() && choices.length > 0) {
                  e.preventDefault()
                  choose(choices[0].tenant_id)
                }
              }}
              placeholder="Search tenants"
              aria-label="Search tenants"
              className="mb-1 h-8 w-full rounded-sm border bg-transparent px-2 text-sm outline-none placeholder:text-muted-foreground focus-visible:ring-2 focus-visible:ring-ring"
            />
          )}
          <ul ref={list} className="max-h-[60svh] overflow-y-auto" aria-label="Tenants">
            {isPlatform && (
              <li className="mb-1 border-b pb-1">
                <button className={item} onClick={() => choose(null)}>
                  <ShieldCheck className="size-4" /> Platform
                  {me.tenant.kind === "platform" && <Check className="ml-auto size-4" />}
                </button>
              </li>
            )}
            {choices.length === 0 && (
              <li className="px-2 py-1.5 text-sm text-muted-foreground">{q ? "No tenant matches" : "No tenants yet"}</li>
            )}
            {choices.map((t) => (
              <li key={t.tenant_id}>
                <button
                  className={item}
                  disabled={!t.enabled && !isPlatform}
                  aria-current={me.tenant.id === t.tenant_id ? "true" : undefined}
                  onClick={() => choose(t.tenant_id)}
                >
                  <Building2 className="size-4 shrink-0" />
                  <span className="min-w-0 flex-1 truncate">{t.name}</span>
                  {!t.enabled && <span className="text-xs text-muted-foreground">suspended</span>}
                  {me.tenant.id === t.tenant_id && <Check className="size-4" />}
                </button>
              </li>
            ))}
          </ul>
        </PopoverContent>
      </Popover>
    </div>
  )
}

function SidebarBody({ items, onNavigate }: { items: NavItem[]; onNavigate?: () => void }) {
  return (
    <div className="flex h-full flex-col bg-sidebar">
      <TenantSwitcher />
      <Nav items={items} onNavigate={onNavigate} />
      <div className="mt-auto border-t border-sidebar-border p-3">
        <AccountMenu />
      </div>
    </div>
  )
}

export function AppShell({ kind = "tenant" }: { kind?: ShellKind }) {
  const items = kind === "platform" ? platformNav : kind === "chooser" ? chooserNav : tenantNav
  const [open, setOpen] = useState(false)
  return (
    <div className="min-h-svh lg:grid lg:grid-cols-[15.5rem_1fr]">
      <aside className="sticky top-0 hidden h-svh lg:block">
        <SidebarBody items={items} />
      </aside>
      <div className="flex items-center gap-2 border-b bg-sidebar px-3 py-2 text-white lg:hidden">
        <Sheet open={open} onOpenChange={setOpen}>
          <SheetTrigger asChild>
            <Button variant="ghost" size="icon" className="text-white hover:bg-sidebar-accent hover:text-white" aria-label="Open menu">
              <Menu className="size-5" />
            </Button>
          </SheetTrigger>
          <SheetContent side="left" className="w-72 border-none p-0">
            <SheetTitle className="sr-only">Menu</SheetTitle>
            <SidebarBody items={items} onNavigate={() => setOpen(false)} />
          </SheetContent>
        </Sheet>
        <Logo className="size-6" />
        <span className="font-semibold">DoubleCheck</span>
      </div>
      <main className="min-w-0">
        <ClockWarning className="border-b border-locked/30 px-6" />
        <Outlet />
      </main>
    </div>
  )
}
