import "./index.css"

import { MutationCache, QueryCache, QueryClient, QueryClientProvider } from "@tanstack/react-query"
import { lazy, StrictMode, Suspense } from "react"
import { createRoot } from "react-dom/client"
import { BrowserRouter, Link, Navigate, Route, Routes } from "react-router"

import { ApiError } from "@/api/client"
import { AppShell } from "@/components/app-shell"
import { Page } from "@/components/common"
import { Button } from "@/components/ui/button"
import { Toaster } from "@/components/ui/sonner"
import { TooltipProvider } from "@/components/ui/tooltip"
import { FullPageSpinner, RequireAuth } from "@/lib/session"
import { ThemeProvider } from "@/lib/theme"
import { LoginPage, SetupPage } from "@/pages/auth"

const AccountPage = lazy(() => import("@/pages/account").then((m) => ({ default: m.AccountPage })))
const ActivityPage = lazy(() => import("@/pages/activity").then((m) => ({ default: m.ActivityPage })))
const ChooseTenantPage = lazy(() => import("@/pages/choose").then((m) => ({ default: m.ChooseTenantPage })))
const AccountsPage = lazy(() => import("@/pages/platform").then((m) => ({ default: m.AccountsPage })))
const AdminsPage = lazy(() => import("@/pages/admins").then((m) => ({ default: m.AdminsPage })))
const DirectoryPage = lazy(() => import("@/pages/directory").then((m) => ({ default: m.DirectoryPage })))
const MachineDetailPage = lazy(() => import("@/pages/machines").then((m) => ({ default: m.MachineDetailPage })))
const MachinesPage = lazy(() => import("@/pages/machines").then((m) => ({ default: m.MachinesPage })))
const PoliciesPage = lazy(() => import("@/pages/policies").then((m) => ({ default: m.PoliciesPage })))
const OverviewPage = lazy(() => import("@/pages/overview").then((m) => ({ default: m.OverviewPage })))
const TenantsPage = lazy(() => import("@/pages/platform").then((m) => ({ default: m.TenantsPage })))
const PlatformSettingsPage = lazy(() => import("@/pages/platform").then((m) => ({ default: m.PlatformSettingsPage })))
const SettingsPage = lazy(() => import("@/pages/settings").then((m) => ({ default: m.SettingsPage })))
const TokensPage = lazy(() => import("@/pages/tokens").then((m) => ({ default: m.TokensPage })))
const UserDetailPage = lazy(() => import("@/pages/user-detail").then((m) => ({ default: m.UserDetailPage })))
const UsersPage = lazy(() => import("@/pages/users").then((m) => ({ default: m.UsersPage })))

// A 401 anywhere means the session ended: forget the signed-in admin so the
// route guard sends the user to the sign-in page.
const onError = (e: unknown) => {
  if (e instanceof ApiError && e.status === 401) queryClient.setQueryData(["me"], null)
}
const queryClient = new QueryClient({
  queryCache: new QueryCache({ onError }),
  mutationCache: new MutationCache({ onError }),
  defaultOptions: {
    queries: {
      retry: (n, e) => !(e instanceof ApiError && e.status > 0 && e.status < 500) && n < 2,
      refetchOnWindowFocus: true,
    },
  },
})

function NotFound() {
  return (
    <Page title="Page not found" description="This address does not exist in the console.">
      <Button asChild>
        <Link to="/">Go to the overview</Link>
      </Button>
    </Page>
  )
}

createRoot(document.getElementById("root")!).render(
  <StrictMode>
    <ThemeProvider>
      <QueryClientProvider client={queryClient}>
        <TooltipProvider>
          <BrowserRouter>
            <Suspense fallback={<FullPageSpinner />}>
            <Routes>
              <Route path="/login" element={<LoginPage />} />
              <Route path="/setup" element={<SetupPage />} />
              <Route
                path="/platform"
                element={
                  <RequireAuth platform>
                    <AppShell kind="platform" />
                  </RequireAuth>
                }
              >
                <Route index element={<TenantsPage />} />
                <Route path="admins" element={<AccountsPage />} />
                <Route path="settings" element={<PlatformSettingsPage />} />
                <Route path="account" element={<AccountPage />} />
                <Route path="*" element={<Navigate to="/platform" replace />} />
              </Route>
              <Route
                path="/choose"
                element={
                  <RequireAuth account>
                    <AppShell kind="chooser" />
                  </RequireAuth>
                }
              >
                <Route index element={<ChooseTenantPage />} />
                <Route path="account" element={<AccountPage />} />
                <Route path="*" element={<Navigate to="/choose" replace />} />
              </Route>
              <Route
                element={
                  <RequireAuth>
                    <AppShell />
                  </RequireAuth>
                }
              >
                <Route index element={<OverviewPage />} />
                <Route path="users" element={<UsersPage />} />
                <Route path="users/:id" element={<UserDetailPage />} />
                <Route path="machines" element={<MachinesPage />} />
                <Route path="machines/:id" element={<MachineDetailPage />} />
                <Route path="enrollment-tokens" element={<TokensPage />} />
                <Route path="activity" element={<ActivityPage />} />
                <Route path="directory" element={<DirectoryPage />} />
                <Route path="policies" element={<PoliciesPage />} />
                <Route path="settings" element={<SettingsPage />} />
                <Route path="admins" element={<AdminsPage />} />
                <Route path="account" element={<AccountPage />} />
                <Route path="*" element={<NotFound />} />
              </Route>
            </Routes>
            </Suspense>
          </BrowserRouter>
          <Toaster position="bottom-right" />
        </TooltipProvider>
      </QueryClientProvider>
    </ThemeProvider>
  </StrictMode>,
)
