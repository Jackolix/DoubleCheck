import { Button, Space, Layout } from 'antd'
import { 
  SecurityScanOutlined, 
  CloudOutlined, 
  DesktopOutlined, 
  SafetyCertificateOutlined,
  UserOutlined,
  SettingOutlined,
  BarChartOutlined,
  GithubOutlined,
  FileTextOutlined,
  LoginOutlined,
  DatabaseOutlined,
  TeamOutlined
} from '@ant-design/icons'
import { useNavigate } from 'react-router-dom'

const { Header, Content, Footer } = Layout

export const LandingPage = () => {
  const navigate = useNavigate()

  return (
    <Layout style={{ background: 'transparent' }}>
      <Header style={{ 
        background: 'rgba(0, 0, 0, 0.8)', 
        padding: '0 48px',
        position: 'fixed',
        width: '100%',
        zIndex: 1000,
        borderBottom: '1px solid rgba(255, 255, 255, 0.1)'
      }}>
        <div style={{ display: 'flex', justifyContent: 'space-between', alignItems: 'center', height: '64px' }}>
          <div style={{ display: 'flex', alignItems: 'center' }}>
            <SecurityScanOutlined style={{ fontSize: '24px', color: '#1890ff', marginRight: '12px' }} />
            <span style={{ fontSize: '20px', fontWeight: 'bold', color: '#ffffff' }}>
              Enterprise 2FA
            </span>
          </div>
          <Space>
            <Button type="link" onClick={() => navigate('/docs')} style={{ color: '#ffffff' }}>
              <FileTextOutlined /> Documentation
            </Button>
            <Button 
              type="link" 
              href="https://github.com/your-org/custom-credential-provider" 
              target="_blank"
              style={{ color: '#ffffff' }}
            >
              <GithubOutlined /> GitHub
            </Button>
            <Button type="primary" onClick={() => navigate('/login')}>
              <LoginOutlined /> Admin Login
            </Button>
          </Space>
        </div>
      </Header>

      <Content style={{ paddingTop: '64px' }}>
        <div className="landing-hero">
          <div className="landing-content">
            <h1 className="landing-title">Enterprise 2FA Authentication System</h1>
            <p className="landing-subtitle">
              Secure your Windows environment with enterprise-grade two-factor authentication.
              Seamlessly integrate with your existing infrastructure using our custom credential provider.
            </p>
            
            <Space size="large" style={{ marginBottom: '3rem' }}>
              <Button type="primary" size="large" onClick={() => navigate('/login')}>
                <LoginOutlined /> Admin Dashboard
              </Button>
              <Button size="large" onClick={() => navigate('/docs')}>
                <FileTextOutlined /> View Documentation
              </Button>
              <Button 
                size="large" 
                href="https://github.com/your-org/custom-credential-provider" 
                target="_blank"
              >
                <GithubOutlined /> GitHub Repository
              </Button>
            </Space>

            <div className="features-grid">
              <div className="feature-card">
                <div className="feature-icon">
                  <SafetyCertificateOutlined />
                </div>
                <h3 className="feature-title">Windows Integration</h3>
                <p className="feature-description">
                  Native Windows Credential Provider that integrates seamlessly with your login experience.
                  Supports both console and RDP authentication.
                </p>
              </div>

              <div className="feature-card">
                <div className="feature-icon">
                  <UserOutlined />
                </div>
                <h3 className="feature-title">User Management</h3>
                <p className="feature-description">
                  Comprehensive user management with automated registration, TOTP setup, and backup codes.
                  Supports Active Directory and Entra ID integration.
                </p>
              </div>

              <div className="feature-card">
                <div className="feature-icon">
                  <DesktopOutlined />
                </div>
                <h3 className="feature-title">Machine Management</h3>
                <p className="feature-description">
                  Monitor and manage all machines with centralized configuration deployment and health monitoring.
                  Real-time status tracking and automated updates.
                </p>
              </div>

              <div className="feature-card">
                <div className="feature-icon">
                  <SettingOutlined />
                </div>
                <h3 className="feature-title">Centralized Configuration</h3>
                <p className="feature-description">
                  Deploy and manage configurations across your entire infrastructure with Group Policy and Intune support.
                  Flexible policy enforcement and compliance reporting.
                </p>
              </div>

              <div className="feature-card">
                <div className="feature-icon">
                  <BarChartOutlined />
                </div>
                <h3 className="feature-title">Analytics & Reporting</h3>
                <p className="feature-description">
                  Detailed authentication analytics, security reports, and audit trails.
                  Real-time monitoring with customizable dashboards and alerts.
                </p>
              </div>

              <div className="feature-card">
                <div className="feature-icon">
                  <SecurityScanOutlined />
                </div>
                <h3 className="feature-title">Enterprise Security</h3>
                <p className="feature-description">
                  Bank-grade security with TLS 1.3, AES-256 encryption, offline caching, and hardware token support.
                  SIEM integration and compliance-ready audit logging.
                </p>
              </div>
            </div>

            <div style={{ margin: '4rem 0', textAlign: 'center' }}>
              <h2 style={{ fontSize: '2.5rem', marginBottom: '2rem', color: '#ffffff' }}>
                Deployment Options
              </h2>
              <p style={{ fontSize: '1.2rem', color: '#a6a6a6', marginBottom: '3rem', maxWidth: '600px', margin: '0 auto 3rem' }}>
                Choose the deployment option that best fits your organization's needs and infrastructure requirements.
              </p>
            </div>

            <div className="deployment-options">
              <div className="deployment-card">
                <DatabaseOutlined style={{ fontSize: '4rem', color: '#1890ff', marginBottom: '1.5rem' }} />
                <h3 className="deployment-title">Self-Hosted</h3>
                <p className="deployment-description">
                  Deploy on your own infrastructure with complete control over your data and configuration.
                  Perfect for organizations with strict compliance requirements.
                </p>
                <ul className="deployment-features">
                  <li>✅ Full data control and privacy</li>
                  <li>✅ On-premises deployment</li>
                  <li>✅ Custom compliance configurations</li>
                  <li>✅ No recurring subscription fees</li>
                  <li>✅ Docker and Kubernetes support</li>
                  <li>✅ High availability clustering</li>
                </ul>
                <Button type="primary" size="large" onClick={() => navigate('/docs')}>
                  <FileTextOutlined /> Setup Guide
                </Button>
              </div>

              <div className="deployment-card cloud">
                <CloudOutlined style={{ fontSize: '4rem', color: '#722ed1', marginBottom: '1.5rem' }} />
                <h3 className="deployment-title">Enterprise Cloud</h3>
                <p className="deployment-description">
                  Fully managed cloud service with enterprise SLA, 24/7 support, and automatic updates.
                  Get started in minutes with our hosted solution.
                </p>
                <ul className="deployment-features">
                  <li>✅ 99.9% uptime SLA</li>
                  <li>✅ 24/7 enterprise support</li>
                  <li>✅ Automatic updates and maintenance</li>
                  <li>✅ Global CDN and load balancing</li>
                  <li>✅ SOC2 Type II certified</li>
                  <li>✅ Multi-tenant architecture</li>
                </ul>
                <Button type="primary" size="large" style={{ backgroundColor: '#722ed1', borderColor: '#722ed1' }}>
                  <TeamOutlined /> Contact Sales
                </Button>
              </div>
            </div>
          </div>
        </div>
      </Content>

      <Footer style={{ 
        background: '#0a0a0a', 
        borderTop: '1px solid rgba(255, 255, 255, 0.1)',
        textAlign: 'center',
        padding: '24px 0'
      }}>
        <p style={{ color: '#666', margin: 0 }}>
          © 2024 Enterprise 2FA Authentication System. Built with security and reliability in mind.
        </p>
        <Space style={{ marginTop: '12px' }}>
          <Button type="link" onClick={() => navigate('/docs')} style={{ color: '#666' }}>
            Documentation
          </Button>
          <Button type="link" href="https://github.com/your-org/custom-credential-provider" target="_blank" style={{ color: '#666' }}>
            GitHub
          </Button>
          <Button type="link" style={{ color: '#666' }}>
            Support
          </Button>
          <Button type="link" style={{ color: '#666' }}>
            Privacy Policy
          </Button>
        </Space>
      </Footer>
    </Layout>
  )
}