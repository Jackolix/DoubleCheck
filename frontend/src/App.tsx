import { BrowserRouter as Router, Routes, Route, Navigate } from 'react-router-dom'
import { QueryClient, QueryClientProvider } from '@tanstack/react-query'
import { ReactQueryDevtools } from '@tanstack/react-query-devtools'
import { ConfigProvider } from 'antd'
import { useAuthStore } from './stores/authStore'
import { AppLayout } from './components/layout/AppLayout'
import { Login } from './pages/Login'
import { Dashboard } from './pages/Dashboard'
import { UsersList } from './pages/Users/UsersList'
import { MachinesList } from './pages/Machines/MachinesList'
import { MachineDetails } from './pages/Machines/MachineDetails'
import { GlobalSettings } from './pages/Settings/GlobalSettings'
import { TokenManagement } from './pages/Settings/TokenManagement'

const queryClient = new QueryClient({
  defaultOptions: {
    queries: {
      retry: 1,
      refetchOnWindowFocus: false,
    },
  },
})

function App() {
  const isAuthenticated = useAuthStore((state) => state.isAuthenticated)

  return (
    <QueryClientProvider client={queryClient}>
      <ConfigProvider
        theme={{
          token: {
            colorPrimary: '#1890ff',
          },
        }}
      >
        {!isAuthenticated ? (
          <Login />
        ) : (
          <Router>
            <AppLayout>
              <Routes>
                <Route path="/" element={<Navigate to="/dashboard" />} />
                <Route path="/dashboard" element={<Dashboard />} />
                <Route path="/users" element={<UsersList />} />
                <Route path="/machines" element={<MachinesList />} />
                <Route path="/machines/:id" element={<MachineDetails />} />
                <Route path="/settings" element={<GlobalSettings />} />
                <Route path="/settings/tokens" element={<TokenManagement />} />
              </Routes>
            </AppLayout>
          </Router>
        )}
      </ConfigProvider>
      <ReactQueryDevtools initialIsOpen={false} />
    </QueryClientProvider>
  )
}

export default App