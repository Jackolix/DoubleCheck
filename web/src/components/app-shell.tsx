import { useMutation } from "@tanstack/react-query"
import {
  Activity,
  Building2,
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
import { useState, type ComponentType } from "react"
import { NavLink, Outlet, useNavigate } from "react-router"

import { api, call } from "@/api/client"
import { ClockWarning } from "@/components/clock-warning"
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
import { Sheet, SheetContent, SheetTitle, SheetTrigger } from "@/components/ui/sheet"
import { useMe, useSignedOut } from "@/lib/session"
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
  { to: "/platform/admins", label: "Platform admins", icon: ShieldCheck },
  { to: "/platform/settings", label: "Settings", icon: Settings },
]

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
  const account = me.admin.role === "platform_admin" ? "/platform/account" : "/account"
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
          Signed in as {me.admin.role.replace("_", " ")}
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

function SidebarBody({ items, onNavigate }: { items: NavItem[]; onNavigate?: () => void }) {
  const { data: me } = useMe()
  return (
    <div className="flex h-full flex-col bg-sidebar">
      <div className="flex items-center gap-2.5 px-6 pt-6 pb-5 text-white">
        <Logo />
        <div className="min-w-0">
          <div className="text-base leading-tight font-semibold">DoubleCheck</div>
          {me && me.mode === "multi" && (
            <div className="truncate text-xs text-sidebar-muted">{me.tenant.kind === "platform" ? "Platform" : me.tenant.name}</div>
          )}
          {me && me.mode === "single" && me.tenant.name !== "DoubleCheck" && (
            <div className="truncate text-xs text-sidebar-muted">{me.tenant.name}</div>
          )}
        </div>
      </div>
      <Nav items={items} onNavigate={onNavigate} />
      <div className="mt-auto border-t border-sidebar-border p-3">
        <AccountMenu />
      </div>
    </div>
  )
}

export function AppShell({ platform }: { platform?: boolean }) {
  const items = platform ? platformNav : tenantNav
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
