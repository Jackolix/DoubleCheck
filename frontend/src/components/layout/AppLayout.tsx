import React, { useState } from 'react';
import {
  Layout,
  Avatar,
  Dropdown,
  Button,
  Space,
  Typography,
  theme,
  type MenuProps
} from 'antd';
import {
  UserOutlined,
  SettingOutlined,
  LogoutOutlined,
  MenuFoldOutlined,
  MenuUnfoldOutlined,
  SafetyOutlined,
  BellOutlined,
  MoonOutlined,
  SunOutlined
} from '@ant-design/icons';
import { useLocation, useNavigate } from 'react-router-dom';
import { useAuthStore } from '../../stores/authStore';
import { useThemeStore } from '../../stores/themeStore';
import NavigationMenu from './NavigationMenu';
import { getBrandingConfig, isSelfHosted } from '../../config/features';

const { Header, Sider, Content } = Layout;
const { Title } = Typography;

interface AppLayoutProps {
  children: React.ReactNode;
}

export const AppLayout: React.FC<AppLayoutProps> = ({ children }) => {
  const [collapsed, setCollapsed] = useState(false);
  const location = useLocation();
  const navigate = useNavigate();
  const { user, logout } = useAuthStore();
  const { isDarkMode, toggleTheme } = useThemeStore();
  const branding = getBrandingConfig();
  const {
    token: { colorBgContainer, borderRadiusLG },
  } = theme.useToken();


  // User dropdown menu
  const userMenuItems: MenuProps['items'] = [
    {
      key: 'profile',
      icon: <UserOutlined />,
      label: 'Profile',
      onClick: () => navigate('/profile'),
    },
    {
      key: 'settings',
      icon: <SettingOutlined />,
      label: 'Settings',
      onClick: () => navigate('/settings'),
    },
    {
      type: 'divider',
    },
    {
      key: 'logout',
      icon: <LogoutOutlined />,
      label: 'Logout',
      onClick: () => {
        logout();
        navigate('/login');
      },
    },
  ];


  return (
    <Layout style={{ minHeight: '100vh' }}>
      <Sider 
        trigger={null} 
        collapsible 
        collapsed={collapsed}
        style={{
          background: colorBgContainer,
          borderRight: '1px solid #f0f0f0',
        }}
      >
        <div style={{ 
          height: 64, 
          display: 'flex', 
          alignItems: 'center', 
          justifyContent: collapsed ? 'center' : 'flex-start',
          padding: collapsed ? 0 : '0 24px',
          borderBottom: '1px solid #f0f0f0'
        }}>
          <SafetyOutlined style={{ 
            fontSize: 24, 
            color: '#1890ff',
            marginRight: collapsed ? 0 : 8
          }} />
          {!collapsed && (
            <Title level={4} style={{ margin: 0, color: '#1890ff' }}>
              {isSelfHosted() ? '2FA Admin' : 'Enterprise 2FA'}
            </Title>
          )}
        </div>
        
        <NavigationMenu />
      </Sider>
      
      <Layout>
        <Header style={{ 
          padding: 0, 
          background: colorBgContainer,
          borderBottom: '1px solid #f0f0f0',
          display: 'flex',
          alignItems: 'center',
          justifyContent: 'space-between'
        }}>
          <div style={{ display: 'flex', alignItems: 'center' }}>
            <Button
              type="text"
              icon={collapsed ? <MenuUnfoldOutlined /> : <MenuFoldOutlined />}
              onClick={() => setCollapsed(!collapsed)}
              style={{
                fontSize: '16px',
                width: 64,
                height: 64,
              }}
            />
            <Title level={4} style={{ margin: 0, marginLeft: 16 }}>
              {location.pathname === '/dashboard' && 'Dashboard'}
              {location.pathname === '/users' && 'Users Management'}
              {location.pathname === '/machines' && 'Machines Management'}
              {location.pathname.startsWith('/machines/') && 'Machine Details'}
              {location.pathname === '/ad-sync' && 'Active Directory Sync'}
              {location.pathname === '/settings' && 'Global Settings'}
              {location.pathname === '/settings/tokens' && 'Token Management'}
            </Title>
          </div>

          <div style={{ marginRight: 24 }}>
            <Space size="middle">
              <Button 
                type="text" 
                icon={isDarkMode ? <SunOutlined /> : <MoonOutlined />} 
                onClick={toggleTheme}
                size="large"
                style={{ color: '#666' }}
                title={isDarkMode ? 'Switch to light mode' : 'Switch to dark mode'}
              />
              <Button 
                type="text" 
                icon={<BellOutlined />} 
                size="large"
                style={{ color: '#666' }}
              />
              
              <Dropdown
                menu={{ items: userMenuItems }}
                placement="bottomRight"
                trigger={['click']}
              >
                <Space style={{ cursor: 'pointer' }}>
                  <Avatar icon={<UserOutlined />} />
                  <span style={{ color: '#666' }}>
                    {user?.username || 'Admin'}
                  </span>
                </Space>
              </Dropdown>
            </Space>
          </div>
        </Header>
        
        <Content
          style={{
            margin: '24px 24px 0',
            minHeight: 280,
          }}
        >
          <div
            style={{
              padding: 24,
              background: colorBgContainer,
              borderRadius: borderRadiusLG,
              minHeight: 'calc(100vh - 112px)',
            }}
          >
            {children}
            
            {/* Branding footer */}
            {branding.showPoweredBy && (
              <div style={{ 
                textAlign: 'center', 
                marginTop: '40px', 
                paddingTop: '20px',
                borderTop: '1px solid #f0f0f0',
                fontSize: '12px',
                color: '#8c8c8c'
              }}>
                🤖 Powered by <a 
                  href="https://github.com/your-repo" 
                  target="_blank" 
                  rel="noopener noreferrer"
                  style={{ color: '#1890ff', textDecoration: 'none' }}
                >
                  Enterprise 2FA
                </a> - Open Source 2FA Solution
              </div>
            )}
          </div>
        </Content>
      </Layout>
    </Layout>
  );
};