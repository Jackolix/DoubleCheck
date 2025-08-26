import { BrowserRouter as Router, Routes, Route, Navigate } from 'react-router-dom'
import { QueryClient, QueryClientProvider } from '@tanstack/react-query'
import { ReactQueryDevtools } from '@tanstack/react-query-devtools'
import { ConfigProvider, theme } from 'antd'
import { useAuthStore } from './stores/authStore'
import { useThemeStore } from './stores/themeStore'
import { initializeFeatures, shouldShowLandingPage, isCloudDeployment } from './config/features'
import { useEffect, useState } from 'react'
import { AppLayout } from './components/layout/AppLayout'
import { Login } from './pages/Login'
import { Dashboard } from './pages/Dashboard'
import { UsersList } from './pages/Users/UsersList'
import { MachinesList } from './pages/Machines/MachinesList'
import { MachineDetails } from './pages/Machines/MachineDetails'
import { GlobalSettings } from './pages/Settings/GlobalSettings'
import { TokenManagement } from './pages/Settings/TokenManagement'
import { LandingPage } from './pages/LandingPage'
import { Documentation } from './pages/Documentation'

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
  const isDarkMode = useThemeStore((state) => state.isDarkMode)
  const [featuresLoaded, setFeaturesLoaded] = useState(false)

  useEffect(() => {
    const loadFeatures = async () => {
      try {
        await initializeFeatures()
        setFeaturesLoaded(true)
      } catch (error) {
        console.error('Failed to initialize features:', error)
        // Continue with defaults
        setFeaturesLoaded(true)
      }
    }

    loadFeatures()
  }, [])

  // Wait for features to load before rendering
  if (!featuresLoaded) {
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

  // Determine if we should show landing page based on feature config
  const showLanding = shouldShowLandingPage() && !isAuthenticated && window.location.pathname === '/'

  return (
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
                <Route path="/" element={<Navigate to="/dashboard" />} />
                <Route path="/dashboard" element={<Dashboard />} />
                <Route path="/users" element={<UsersList />} />
                <Route path="/machines" element={<MachinesList />} />
                <Route path="/machines/:id" element={<MachineDetails />} />
                <Route path="/settings" element={<GlobalSettings />} />
                <Route path="/settings/tokens" element={<TokenManagement />} />
              </Routes>
            </AppLayout>
          )}
        </Router>
      </ConfigProvider>
      <ReactQueryDevtools initialIsOpen={false} />
    </QueryClientProvider>
  )
}

export default App