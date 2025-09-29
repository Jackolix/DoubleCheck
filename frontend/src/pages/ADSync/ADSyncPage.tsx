import React, { useState } from 'react';
import {
  Card,
  Tabs,
  Space,
  Typography,
  Alert,
  Divider
} from 'antd';
import {
  DashboardOutlined,
  HistoryOutlined,
  SettingOutlined,
  CheckCircleOutlined,
  InfoCircleOutlined
} from '@ant-design/icons';
import { ADSyncDashboard } from '../../components/ADSync/ADSyncDashboard';
import { ADSyncHistory } from '../../components/ADSync/ADSyncHistory';
import { ADSyncWizard } from '../../components/ADSync/ADSyncWizard';
import { ConnectionTester } from '../../components/ADSync/ConnectionTester';

const { Title, Paragraph, Text } = Typography;

export const ADSyncPage: React.FC = () => {
  const [activeTab, setActiveTab] = useState('dashboard');

  const tabItems = [
    {
      key: 'dashboard',
      label: (
        <span>
          <DashboardOutlined />
          Dashboard
        </span>
      ),
      children: <ADSyncDashboard />,
    },
    {
      key: 'history',
      label: (
        <span>
          <HistoryOutlined />
          Sync History
        </span>
      ),
      children: <ADSyncHistory />,
    },
    {
      key: 'configure',
      label: (
        <span>
          <SettingOutlined />
          Configuration
        </span>
      ),
      children: (
        <ADSyncWizard
          onComplete={() => {
            setActiveTab('dashboard');
          }}
        />
      ),
    },
    {
      key: 'test',
      label: (
        <span>
          <CheckCircleOutlined />
          Connection Test
        </span>
      ),
      children: <ConnectionTester />,
    },
  ];

  const renderHeader = () => (
    <Card style={{ marginBottom: 24 }}>
      <Space direction="vertical" size="small" style={{ width: '100%' }}>
        <Title level={2} style={{ margin: 0 }}>
          Active Directory Sync
        </Title>
        <Paragraph style={{ margin: 0, fontSize: '16px' }}>
          Automatically synchronize users from your Active Directory (LDAP or Entra ID) 
          to enable seamless 2FA authentication across your organization.
        </Paragraph>
        
        <Divider style={{ margin: '16px 0' }} />
        
        <Alert
          type="info"
          message="Getting Started"
          description={
            <div>
              <Text>
                Configure AD sync to automatically import users from your directory service:
              </Text>
              <ol style={{ margin: '8px 0 0 16px' }}>
                <li><strong>Configure Connection:</strong> Set up LDAP or Entra ID connection parameters</li>
                <li><strong>Test Connection:</strong> Verify connectivity and permissions</li>
                <li><strong>Map Attributes:</strong> Configure how AD attributes map to user fields</li>
                <li><strong>Enable Sync:</strong> Activate automatic synchronization with scheduling</li>
              </ol>
            </div>
          }
          showIcon
          icon={<InfoCircleOutlined />}
          style={{ marginTop: 8 }}
        />
      </Space>
    </Card>
  );

  return (
    <div>
      {renderHeader()}
      
      <Tabs
        activeKey={activeTab}
        onChange={setActiveTab}
        items={tabItems}
        size="large"
        tabBarStyle={{ marginBottom: 24 }}
      />
    </div>
  );
};

export default ADSyncPage;