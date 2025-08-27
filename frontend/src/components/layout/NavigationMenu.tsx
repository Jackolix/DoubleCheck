import React from 'react';
import { Menu } from 'antd';
import type { MenuProps } from 'antd';
import { 
  DashboardOutlined, 
  UserOutlined, 
  DesktopOutlined, 
  SettingOutlined,
  TeamOutlined,
  BarChartOutlined,
  CreditCardOutlined,
  BookOutlined,
  SyncOutlined
} from '@ant-design/icons';
import { useLocation, useNavigate } from 'react-router-dom';
import { 
  isFeatureEnabled, 
  hasOrganizationManagement, 
  hasBilling, 
  hasAdvancedAnalytics
} from '../../config/features';

type MenuItem = Required<MenuProps>['items'][number];

const NavigationMenu: React.FC = () => {
  const location = useLocation();
  const navigate = useNavigate();

  // Helper function to create menu items
  const createMenuItem = (
    key: string,
    label: string,
    icon?: React.ReactNode,
    children?: MenuItem[],
    type?: 'group',
    disabled?: boolean
  ): MenuItem => ({
    key,
    icon,
    children,
    label,
    type,
    disabled,
  } as MenuItem);

  // Build menu items based on available features
  const getMenuItems = (): MenuItem[] => {
    const items: MenuItem[] = [
      createMenuItem('/dashboard', 'Dashboard', <DashboardOutlined />),
      createMenuItem('/users', 'Users', <UserOutlined />),
      createMenuItem('/machines', 'Machines', <DesktopOutlined />),
      createMenuItem('/ad-sync', 'AD Sync', <SyncOutlined />),
    ];

    // Organization Management (multi-tenant feature)
    if (hasOrganizationManagement()) {
      items.push(
        createMenuItem('/organizations', 'Organizations', <TeamOutlined />)
      );
    }

    // Advanced Analytics (commercial feature)
    if (hasAdvancedAnalytics()) {
      items.push(
        createMenuItem('/analytics', 'Analytics', <BarChartOutlined />)
      );
    }

    // Billing (cloud feature)
    if (hasBilling()) {
      items.push(
        createMenuItem('/billing', 'Billing', <CreditCardOutlined />)
      );
    }

    // Settings submenu
    const settingsChildren: MenuItem[] = [
      createMenuItem('/settings', 'Global Settings'),
      createMenuItem('/settings/tokens', 'Token Management'),
    ];

    // Add SSO settings if available
    if (isFeatureEnabled('ssoIntegration')) {
      settingsChildren.push(
        createMenuItem('/settings/sso', 'SSO Configuration')
      );
    }

    // Add security settings
    settingsChildren.push(
      createMenuItem('/settings/security', 'Security')
    );

    items.push(
      createMenuItem('settings', 'Settings', <SettingOutlined />, settingsChildren)
    );

    // Documentation (always available)
    items.push(
      createMenuItem('/docs', 'Documentation', <BookOutlined />)
    );

    // Self-hosted specific items - license removed for now
    // if (isSelfHosted()) {
    //   items.push(
    //     createMenuItem('/license', 'License', <SafetyOutlined />)
    //   );
    // }

    return items;
  };

  const handleMenuClick = ({ key }: { key: string }) => {
    // Handle submenu clicks - don't navigate for parent items
    if (key.startsWith('/')) {
      navigate(key);
    }
  };

  // Get current selected key based on location
  const getSelectedKey = (): string[] => {
    const path = location.pathname;
    
    // Handle settings submenu
    if (path.startsWith('/settings/')) {
      return [path];
    }
    
    // Handle other routes
    return [path];
  };

  // Get open keys for submenus
  const getOpenKeys = (): string[] => {
    const path = location.pathname;
    
    if (path.startsWith('/settings/')) {
      return ['settings'];
    }
    
    return [];
  };

  return (
    <Menu
      mode="inline"
      selectedKeys={getSelectedKey()}
      defaultOpenKeys={getOpenKeys()}
      items={getMenuItems()}
      onClick={handleMenuClick}
      style={{ height: '100%', borderRight: 0 }}
    />
  );
};

export default NavigationMenu;