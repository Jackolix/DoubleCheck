import { BrowserRouter as Router, Routes, Route, Navigate } from 'react-router-dom'
import { QueryClient, QueryClientProvider } from '@tanstack/react-query'
import { ReactQueryDevtools } from '@tanstack/react-query-devtools'
import { ConfigProvider, theme, App as AntdApp } from 'antd'
import { useAuthStore } from './stores/authStore'
import { useThemeStore } from './stores/themeStore'
import { useEffect, useState } from 'react'
import { AppLayout } from './components/layout/AppLayout'
import { Login } from './pages/Login'
import { Dashboard } from './pages/Dashboard'
import { UsersList } from './pages/Users/UsersList'
import { UserDetail } from './pages/Users/UserDetail'
import { MachinesList } from './pages/Machines/MachinesList'
import { MachineDetails } from './pages/Machines/MachineDetails'
import { GlobalSettings } from './pages/Settings/GlobalSettings'
import { TokenManagement } from './pages/Settings/TokenManagement'
import { LandingPage } from './pages/LandingPage'
import { Documentation } from './pages/Documentation'
import { SetupWizard } from './pages/SetupWizard'
import { ErrorBoundary } from './components/ErrorBoundary'
import { ADSyncPage } from './pages/ADSync/ADSyncPage'
import apiService from './services/api'

const queryClient = new QueryClient({
  defaultOptions: {
    queries: {
      retry: 1,
      refetchOnWindowFocus: false,
      staleTime: 30000,
      gcTime: 300000,
    },
  },
})

function App() {
  const isAuthenticated = useAuthStore((state) => state.isAuthenticated)
  const isDarkMode = useThemeStore((state) => state.isDarkMode)
  const [featuresLoaded, setFeaturesLoaded] = useState(false)
  const [setupStatus, setSetupStatus] = useState<{requires_setup: boolean, checked: boolean}>({
    requires_setup: false,
    checked: false
  })

  useEffect(() => {
    const initializeApp = async () => {
      try {
        // Set features loaded immediately since we're not using complex features
        setFeaturesLoaded(true)

        // Check if setup is needed for self-hosted deployments
        const deploymentMode = import.meta.env.VITE_DEPLOYMENT_MODE || 'self-hosted'
        if (deploymentMode === 'self-hosted') {
          try {
            const status = await apiService.checkSetupStatus()
            setSetupStatus({
              requires_setup: status.requires_setup,
              checked: true
            })
          } catch (error) {
            console.error('Failed to check setup status:', error)
            // Assume setup is not needed if we can't check
            setSetupStatus({
              requires_setup: false,
              checked: true
            })
          }
        } else {
          // Cloud deployment doesn't need setup check
          setSetupStatus({
            requires_setup: false,
            checked: true
          })
        }
      } catch (error) {
        console.error('Failed to initialize app:', error)
        // Continue with defaults
        setFeaturesLoaded(true)
        setSetupStatus({
          requires_setup: false,
          checked: true
        })
      }
    }

    initializeApp()
  }, [])

  // Wait for features and setup status to load before rendering
  if (!featuresLoaded || !setupStatus.checked) {
    return (
      <div style={{
        display: 'flex',
        justifyContent: 'center',
        alignItems: 'center',
        height: '100vh',
        fontSize: '18px'
      }}>
        Initializing Enterprise 2FA...
      </div>
    )
  }

  // Show setup wizard if setup is required
  if (setupStatus.requires_setup) {
    return (
      <ErrorBoundary>
        <QueryClientProvider client={queryClient}>
          <ConfigProvider
            theme={{
              algorithm: isDarkMode ? theme.darkAlgorithm : theme.defaultAlgorithm,
              token: {
                colorPrimary: '#1890ff',
                colorBgBase: isDarkMode ? '#141414' : '#ffffff',
                colorTextBase: isDarkMode ? '#ffffff' : '#000000',
              },
            }}
          >
            <AntdApp>
              <Router>
                <Routes>
                  <Route path="*" element={<SetupWizard />} />
                </Routes>
              </Router>
            </AntdApp>
          </ConfigProvider>
          <ReactQueryDevtools initialIsOpen={false} />
        </QueryClientProvider>
      </ErrorBoundary>
    )
  }

  // Determine if we should show landing page based on environment variable
  const showLanding = (import.meta.env.VITE_SHOW_LANDING_PAGE === 'true') && !isAuthenticated && window.location.pathname === '/'

  return (
    <ErrorBoundary>
      <QueryClientProvider client={queryClient}>
        <ConfigProvider
          theme={{
            algorithm: isDarkMode ? theme.darkAlgorithm : theme.defaultAlgorithm,
            token: {
              colorPrimary: '#1890ff',
              colorBgBase: isDarkMode ? '#141414' : '#ffffff',
              colorTextBase: isDarkMode ? '#ffffff' : '#000000',
            },
          }}
        >
          <AntdApp>
            <Router>
            {showLanding ? (
              <Routes>
                <Route path="/" element={<LandingPage />} />
                <Route path="/login" element={<Login />} />
                <Route path="/docs" element={<Documentation />} />
                <Route path="*" element={<Navigate to="/" />} />
              </Routes>
            ) : !isAuthenticated ? (
              <Routes>
                <Route path="*" element={<Login />} />
              </Routes>
            ) : (
              <AppLayout>
                <Routes>
                  <Route path="/login" element={<Navigate to="/dashboard" replace />} />
                  <Route path="/" element={<Navigate to="/dashboard" />} />
                  <Route path="/dashboard" element={<Dashboard />} />
                  <Route path="/users" element={<UsersList />} />
                  <Route path="/users/:userId" element={<UserDetail />} />
                  <Route path="/machines" element={<MachinesList />} />
                  <Route path="/machines/:id" element={<MachineDetails />} />
                  <Route path="/ad-sync" element={<ADSyncPage />} />
                  <Route path="/settings" element={<GlobalSettings />} />
                  <Route path="/settings/tokens" element={<TokenManagement />} />
                  <Route path="/docs" element={<Documentation />} />
                  <Route path="*" element={<Navigate to="/dashboard" />} />
                </Routes>
              </AppLayout>
            )}
            </Router>
          </AntdApp>
        </ConfigProvider>
        <ReactQueryDevtools initialIsOpen={false} />
      </QueryClientProvider>
    </ErrorBoundary>
  )
}

export default App