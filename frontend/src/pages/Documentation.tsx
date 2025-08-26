import { Layout, Menu, Typography, Card, Space, Button, Alert } from 'antd'
import { 
  HomeOutlined,
  SettingOutlined,
  CloudOutlined,
  DesktopOutlined,
  SafetyOutlined,
  FileTextOutlined,
  GithubOutlined,
  ArrowLeftOutlined,
  DownloadOutlined,
  PlayCircleOutlined,
  BookOutlined,
  ToolOutlined
} from '@ant-design/icons'
import { useState } from 'react'
import { useNavigate } from 'react-router-dom'

const { Header, Sider, Content } = Layout
const { Title, Paragraph, Text } = Typography

type DocSection = 'overview' | 'quick-start' | 'installation' | 'configuration' | 'deployment' | 'api' | 'troubleshooting'

export const Documentation = () => {
  const [activeSection, setActiveSection] = useState<DocSection>('overview')
  const navigate = useNavigate()

  const menuItems = [
    { key: 'overview', icon: <HomeOutlined />, label: 'Overview' },
    { key: 'quick-start', icon: <PlayCircleOutlined />, label: 'Quick Start' },
    { key: 'installation', icon: <DownloadOutlined />, label: 'Installation' },
    { key: 'configuration', icon: <SettingOutlined />, label: 'Configuration' },
    { key: 'deployment', icon: <CloudOutlined />, label: 'Deployment' },
    { key: 'api', icon: <BookOutlined />, label: 'API Reference' },
    { key: 'troubleshooting', icon: <ToolOutlined />, label: 'Troubleshooting' },
  ]

  const renderContent = () => {
    switch (activeSection) {
      case 'overview':
        return (
          <div>
            <Title level={1}>2FA Credential Provider</Title>
            <Paragraph style={{ fontSize: '18px', color: '#a6a6a6' }}>
              Adds 2FA to Windows login using TOTP (Google Authenticator, Authy, etc).
            </Paragraph>

            <Title level={2}>What it does</Title>
            <ul style={{ color: '#a6a6a6', lineHeight: '1.8' }}>
              <li>Adds 2FA prompt to Windows login screen</li>
              <li>Works with TOTP apps (Google Authenticator, Authy, etc.)</li>
              <li>Caches codes for offline use</li>
              <li>Web interface for managing users and machines</li>
              <li>Works over RDP and console logins</li>
            </ul>

            <Title level={2}>Components</Title>
            <ul style={{ color: '#a6a6a6', lineHeight: '1.8' }}>
              <li><strong style={{ color: '#fff' }}>Windows Client (C++)</strong> - Credential provider DLL that Windows loads</li>
              <li><strong style={{ color: '#fff' }}>Go Backend</strong> - HTTP API for validating codes</li>
              <li><strong style={{ color: '#fff' }}>React Frontend</strong> - Web admin interface</li>
              <li><strong style={{ color: '#fff' }}>PostgreSQL Database</strong> - Stores users, machines, and audit logs</li>
            </ul>
          </div>
        )

      case 'quick-start':
        return (
          <div>
            <Title level={1}>Quick Start</Title>
            <Paragraph style={{ fontSize: '18px', color: '#a6a6a6' }}>
              Get the 2FA system running in a few steps.
            </Paragraph>

            <Title level={2}>1. Deploy Server</Title>
            <Card>
              <pre style={{ background: '#1f1f1f', padding: '16px', borderRadius: '6px', overflow: 'auto' }}>
{`git clone <repository>
cd custom-credential-provider
cp .env.example .env
# Edit .env with your passwords
docker-compose -f docker-compose.self-host.yml up -d`}
              </pre>
            </Card>

            <Title level={2}>2. Build Windows Installer</Title>
            <Card>
              <pre style={{ background: '#1f1f1f', padding: '16px', borderRadius: '6px', overflow: 'auto' }}>
{`# Install WiX
dotnet tool install --global wix

# Build MSI
cd installer
wix build Product-configurable.wxs -arch x64`}
              </pre>
            </Card>

            <Title level={2}>3. Deploy to Windows Machines</Title>
            <Card>
              <pre style={{ background: '#1f1f1f', padding: '16px', borderRadius: '6px', overflow: 'auto' }}>
{`# Install with server URL
msiexec /i Enterprise2FACredentialProvider.msi /quiet ^
  SERVER_ENDPOINT="https://your-server.com/api/v1"`}
              </pre>
            </Card>

            <Title level={2}>4. Access Web Interface</Title>
            <Paragraph>
              Navigate to <Text code>http://localhost</Text> to manage users and machines.
            </Paragraph>
          </div>
        )

      case 'installation':
        return (
          <div>
            <Title level={1}>Installation Guide</Title>

            <Title level={2}>System Requirements</Title>
            <Card style={{ marginBottom: '24px' }}>
              <Title level={4}>Server Requirements</Title>
              <ul style={{ color: '#a6a6a6' }}>
                <li>Windows Server 2019+ or Linux</li>
                <li>4GB RAM minimum, 8GB recommended</li>
                <li>PostgreSQL 15+</li>
                <li>Redis 7+</li>
                <li>TLS certificate for production</li>
              </ul>

              <Title level={4}>Client Requirements</Title>
              <ul style={{ color: '#a6a6a6' }}>
                <li>Windows 10/11 or Windows Server 2019+</li>
                <li>Local Administrator rights for installation</li>
                <li>Network access to authentication server</li>
                <li>TOTP authenticator app (Google Authenticator, Authy, etc.)</li>
              </ul>
            </Card>

            <Title level={2}>Backend Installation</Title>
            <Card>
              <Title level={4}>Docker Deployment (Recommended)</Title>
              <pre style={{ background: '#1f1f1f', padding: '16px', borderRadius: '6px', overflow: 'auto' }}>
{`# Download docker-compose.yml
wget https://raw.githubusercontent.com/your-org/custom-credential-provider/main/docker-compose.yml

# Configure environment
cp .env.example .env
# Edit .env with your database passwords and settings

# Start all services
docker-compose up -d

# Check status
docker-compose ps`}
              </pre>
            </Card>

            <Title level={2}>Credential Provider Installation</Title>
            <Card>
              <Title level={4}>Group Policy Deployment</Title>
              <pre style={{ background: '#1f1f1f', padding: '16px', borderRadius: '6px', overflow: 'auto' }}>
{`# Copy MSI to network share
copy Enterprise2FACredentialProvider.msi \\\\domain\\sysvol\\software\\

# Create GPO software installation policy
# Computer Configuration > Policies > Software Settings > Software Installation`}
              </pre>

              <Title level={4}>Manual Installation</Title>
              <pre style={{ background: '#1f1f1f', padding: '16px', borderRadius: '6px', overflow: 'auto' }}>
{`# Run as Administrator
msiexec /i Enterprise2FACredentialProvider.msi /quiet /l*v install.log

# Verify installation
reg query "HKLM\\SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Authentication\\Credential Providers"`}
              </pre>
            </Card>
          </div>
        )

      case 'configuration':
        return (
          <div>
            <Title level={1}>Configuration</Title>

            <Title level={2}>Server Configuration</Title>
            <Card>
              <pre style={{ background: '#1f1f1f', padding: '16px', borderRadius: '6px', overflow: 'auto' }}>
{`# config.yaml
server:
  port: "8443"
  host: "0.0.0.0"
  tls:
    enabled: true
    cert_file: "/app/certs/server.crt"
    key_file: "/app/certs/server.key"

database:
  url: "postgresql://user:pass@host:5432/twofa_db?sslmode=prefer"
  max_open_conns: 25
  max_idle_conns: 10

2fa:
  totp_issuer: "Your Company"
  backup_codes_count: 10
  cache_duration_hours: 24

security:
  jwt_secret: "your-secret-key"
  password_hash_cost: 12
  rate_limit_requests: 100
  rate_limit_window: "1m"`}
              </pre>
            </Card>

            <Title level={2}>Client Configuration</Title>
            <Card>
              <pre style={{ background: '#1f1f1f', padding: '16px', borderRadius: '6px', overflow: 'auto' }}>
{`# Registry configuration (run as Administrator)
reg add "HKLM\\SOFTWARE\\Enterprise2FA" /v ServerEndpoint /t REG_SZ /d "https://your-server/api/v1"
reg add "HKLM\\SOFTWARE\\Enterprise2FA" /v Enabled /t REG_DWORD /d 1
reg add "HKLM\\SOFTWARE\\Enterprise2FA" /v TimeoutSeconds /t REG_DWORD /d 30
reg add "HKLM\\SOFTWARE\\Enterprise2FA" /v OfflineModeEnabled /t REG_DWORD /d 1`}
              </pre>
            </Card>

            <Title level={2}>Policy Configuration</Title>
            <Card>
              <Paragraph>Use the web admin interface to configure:</Paragraph>
              <ul style={{ color: '#a6a6a6' }}>
                <li>2FA enforcement policies</li>
                <li>User exemptions</li>
                <li>Machine-specific settings</li>
                <li>Backup code policies</li>
                <li>Session timeout settings</li>
              </ul>
            </Card>
          </div>
        )

      case 'deployment':
        return (
          <div>
            <Title level={1}>Deployment Options</Title>

            <Title level={2}>Self-Hosted Deployment</Title>
            <Card style={{ marginBottom: '24px' }}>
              <Title level={4}>Docker Compose (Recommended)</Title>
              <Paragraph>Perfect for small to medium deployments (up to 10,000 users)</Paragraph>
              <Button type="primary" icon={<DownloadOutlined />}>
                Download Docker Compose
              </Button>
            </Card>

            <Card style={{ marginBottom: '24px' }}>
              <Title level={4}>Kubernetes</Title>
              <Paragraph>Scalable deployment for enterprise environments (10,000+ users)</Paragraph>
              <Button type="primary" icon={<DownloadOutlined />}>
                Download Helm Charts
              </Button>
            </Card>

            <Title level={2}>Enterprise Cloud</Title>
            <Card>
              <Title level={4}>Fully Managed Service</Title>
              <ul style={{ color: '#a6a6a6' }}>
                <li>99.9% uptime SLA</li>
                <li>24/7 enterprise support</li>
                <li>Automatic updates</li>
                <li>SOC2 Type II certified</li>
                <li>Global CDN</li>
              </ul>
              <Button type="primary" style={{ backgroundColor: '#722ed1', borderColor: '#722ed1' }}>
                Contact Sales
              </Button>
            </Card>

            <Title level={2}>High Availability Setup</Title>
            <Card>
              <pre style={{ background: '#1f1f1f', padding: '16px', borderRadius: '6px', overflow: 'auto' }}>
{`# Load balancer configuration
upstream backend {
    server backend1:8443;
    server backend2:8443;
    server backend3:8443;
}

# Database clustering with PostgreSQL
# Redis clustering for session storage
# Certificate management with Let's Encrypt`}
              </pre>
            </Card>
          </div>
        )

      case 'api':
        return (
          <div>
            <Title level={1}>API Reference</Title>

            <Title level={2}>Authentication Endpoints</Title>
            <Card style={{ marginBottom: '24px' }}>
              <Title level={4}>POST /api/v1/auth/validate</Title>
              <Paragraph>Validate user credentials and OTP code</Paragraph>
              <pre style={{ background: '#1f1f1f', padding: '16px', borderRadius: '6px', overflow: 'auto' }}>
{`// Request
{
  "machine_guid": "12345678-1234-5678-9abc-123456789012",
  "username": "john.doe",
  "domain": "COMPANY",
  "otp_code": "123456",
  "method_type": "totp"
}

// Response
{
  "success": true,
  "message": "Authentication successful",
  "cache_duration_hours": 24,
  "offline_codes": ["hash1", "hash2", ...]
}`}
              </pre>
            </Card>

            <Title level={2}>User Management</Title>
            <Card style={{ marginBottom: '24px' }}>
              <Title level={4}>GET /api/v1/users</Title>
              <Paragraph>List all users with pagination</Paragraph>
              <pre style={{ background: '#1f1f1f', padding: '16px', borderRadius: '6px', overflow: 'auto' }}>
{`// Response
{
  "users": [
    {
      "id": "uuid",
      "username": "john.doe",
      "domain": "COMPANY",
      "display_name": "John Doe",
      "is_enabled": true,
      "require_2fa": true,
      "last_login": "2024-01-15T10:00:00Z",
      "twofa_methods": [...]
    }
  ],
  "total": 127,
  "page": 1,
  "per_page": 50
}`}
              </pre>
            </Card>

            <Title level={2}>Machine Management</Title>
            <Card>
              <Title level={4}>POST /api/v1/machines/register</Title>
              <Paragraph>Register a new machine</Paragraph>
              <pre style={{ background: '#1f1f1f', padding: '16px', borderRadius: '6px', overflow: 'auto' }}>
{`// Request
{
  "machine_guid": "12345678-1234-5678-9abc-123456789012",
  "hostname": "WORKSTATION-01",
  "ip_address": "192.168.1.100",
  "os_version": "Windows 11 Pro",
  "credential_provider_version": "1.0.0"
}

// Response
{
  "success": true,
  "machine_id": "uuid",
  "config": { ... }
}`}
              </pre>
            </Card>
          </div>
        )

      case 'troubleshooting':
        return (
          <div>
            <Title level={1}>Troubleshooting</Title>

            <Title level={2}>Common Issues</Title>
            
            <Card style={{ marginBottom: '24px' }}>
              <Title level={4}>Credential Provider Not Visible</Title>
              <Alert message="Check Windows Registry" type="warning" style={{ marginBottom: '16px' }} />
              <pre style={{ background: '#1f1f1f', padding: '16px', borderRadius: '6px', overflow: 'auto' }}>
{`# Verify registration
reg query "HKLM\\SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Authentication\\Credential Providers\\{YOUR-GUID}"

# Check event logs
eventvwr.msc → Windows Logs → System`}
              </pre>
            </Card>

            <Card style={{ marginBottom: '24px' }}>
              <Title level={4}>Authentication Failures</Title>
              <Alert message="Network and Certificate Issues" type="error" style={{ marginBottom: '16px' }} />
              <ul style={{ color: '#a6a6a6' }}>
                <li>Verify server endpoint is accessible from client</li>
                <li>Check TLS certificate validity</li>
                <li>Confirm time synchronization (NTP)</li>
                <li>Review server logs for detailed error messages</li>
              </ul>
            </Card>

            <Card style={{ marginBottom: '24px' }}>
              <Title level={4}>Database Connection Issues</Title>
              <pre style={{ background: '#1f1f1f', padding: '16px', borderRadius: '6px', overflow: 'auto' }}>
{`# Test database connection
psql -h localhost -U twofa_user -d twofa_db

# Check connection pool settings
docker logs 2fa-server

# Verify PostgreSQL configuration
cat /etc/postgresql/15/main/postgresql.conf | grep max_connections`}
              </pre>
            </Card>

            <Title level={2}>Log Locations</Title>
            <Card>
              <ul style={{ color: '#a6a6a6' }}>
                <li><strong style={{ color: '#fff' }}>Client Logs:</strong> <Text code>C:\ProgramData\Enterprise2FA\logs\</Text></li>
                <li><strong style={{ color: '#fff' }}>Server Logs:</strong> <Text code>/var/log/2fa-server/</Text></li>
                <li><strong style={{ color: '#fff' }}>Windows Event Log:</strong> <Text code>Windows Logs → Application</Text></li>
                <li><strong style={{ color: '#fff' }}>Database Logs:</strong> <Text code>/var/log/postgresql/</Text></li>
              </ul>
            </Card>

            <Title level={2}>Support Channels</Title>
            <Space direction="vertical" style={{ width: '100%' }}>
              <Button type="primary" icon={<GithubOutlined />} href="https://github.com/your-org/custom-credential-provider/issues" target="_blank">
                GitHub Issues
              </Button>
              <Button icon={<FileTextOutlined />}>
                Enterprise Support Portal
              </Button>
            </Space>
          </div>
        )

      default:
        return null
    }
  }

  return (
    <Layout style={{ minHeight: '100vh' }}>
      <Header style={{ 
        background: 'rgba(0, 0, 0, 0.8)', 
        padding: '0 48px',
        borderBottom: '1px solid rgba(255, 255, 255, 0.1)'
      }}>
        <div style={{ display: 'flex', justifyContent: 'space-between', alignItems: 'center', height: '64px' }}>
          <div style={{ display: 'flex', alignItems: 'center' }}>
            <Button 
              type="text" 
              icon={<ArrowLeftOutlined />} 
              onClick={() => navigate('/')}
              style={{ color: '#ffffff', marginRight: '16px' }}
            >
              Back to Home
            </Button>
            <FileTextOutlined style={{ fontSize: '24px', color: '#1890ff', marginRight: '12px' }} />
            <span style={{ fontSize: '20px', fontWeight: 'bold', color: '#ffffff' }}>
              Documentation
            </span>
          </div>
          <Button 
            type="link" 
            href="https://github.com/your-org/custom-credential-provider" 
            target="_blank"
            style={{ color: '#ffffff' }}
          >
            <GithubOutlined /> GitHub
          </Button>
        </div>
      </Header>

      <Layout>
        <Sider width={280} style={{ background: '#1f1f1f', borderRight: '1px solid rgba(255, 255, 255, 0.1)' }}>
          <Menu
            mode="inline"
            selectedKeys={[activeSection]}
            style={{ background: 'transparent', border: 'none', paddingTop: '24px' }}
            items={menuItems}
            onClick={({ key }) => setActiveSection(key as DocSection)}
            theme="dark"
          />
        </Sider>
        
        <Layout style={{ padding: '24px' }}>
          <Content style={{ 
            background: 'transparent',
            padding: '0 24px',
            maxWidth: '800px'
          }}>
            {renderContent()}
          </Content>
        </Layout>
      </Layout>
    </Layout>
  )
}