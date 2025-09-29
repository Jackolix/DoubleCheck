import React from 'react';
import {
  Row,
  Col,
  Card,
  Statistic,
  Space,
  Typography,
  Table,
  Tag,
  Progress,
  Alert,
  Button,
  Divider
} from 'antd';
import {
  UserOutlined,
  DesktopOutlined,
  CheckCircleOutlined,
  ExclamationCircleOutlined,
  LockOutlined,
  EyeOutlined,
  ReloadOutlined
} from '@ant-design/icons';
import { useQuery } from '@tanstack/react-query';
import { format } from 'date-fns';
import apiService from '../services/api';
import { QuickTest2FA } from '../components/QuickTest2FA';

const { Title, Text } = Typography;

interface RecentActivity {
  id: string;
  type: 'success' | 'failure' | 'registration' | 'lock';
  message: string;
  timestamp: string;
  user?: string;
  machine?: string;
}

export const Dashboard: React.FC = () => {
  const { data: stats, isLoading: statsLoading, refetch: refetchStats } = useQuery({
    queryKey: ['dashboard-stats'],
    queryFn: apiService.getDashboardStats,
    refetchInterval: 30000, // Refresh every 30 seconds
  });

  const { data: recentActivity = [], isLoading: activityLoading, refetch: refetchActivity } = useQuery({
    queryKey: ['recent-activity'],
    queryFn: () => apiService.getRecentActivity(5),
    refetchInterval: 30000, // Refresh every 30 seconds
  });

  // Mock recent activity data (fallback)
  const mockRecentActivity: RecentActivity[] = [
    {
      id: '1',
      type: 'success',
      message: 'Successful TOTP authentication',
      timestamp: new Date(Date.now() - 5 * 60 * 1000).toISOString(),
      user: 'john.doe@company.com',
      machine: 'WORKSTATION-001'
    },
    {
      id: '2',
      type: 'registration',
      message: 'New TOTP setup completed',
      timestamp: new Date(Date.now() - 15 * 60 * 1000).toISOString(),
      user: 'jane.smith@company.com',
    },
    {
      id: '3',
      type: 'failure',
      message: 'Failed authentication attempt',
      timestamp: new Date(Date.now() - 25 * 60 * 1000).toISOString(),
      user: 'bob.wilson@company.com',
      machine: 'WORKSTATION-045'
    },
    {
      id: '4',
      type: 'lock',
      message: 'Account locked due to multiple failures',
      timestamp: new Date(Date.now() - 45 * 60 * 1000).toISOString(),
      user: 'alice.brown@company.com',
    },
    {
      id: '5',
      type: 'success',
      message: 'Machine registration completed',
      timestamp: new Date(Date.now() - 2 * 60 * 60 * 1000).toISOString(),
      machine: 'LAPTOP-789'
    }
  ];

  const activityColumns = [
    {
      title: 'Type',
      dataIndex: 'type',
      key: 'type',
      width: 100,
      render: (type: string) => {
        const config = {
          success: { color: 'success', icon: <CheckCircleOutlined /> },
          failure: { color: 'error', icon: <ExclamationCircleOutlined /> },
          registration: { color: 'processing', icon: <UserOutlined /> },
          lock: { color: 'warning', icon: <LockOutlined /> }
        };
        const { color, icon } = config[type as keyof typeof config] || config.success;
        return <Tag color={color} icon={icon}>{type.toUpperCase()}</Tag>;
      }
    },
    {
      title: 'Message',
      dataIndex: 'message',
      key: 'message',
    },
    {
      title: 'User/Machine',
      key: 'entity',
      render: (_: any, record: RecentActivity) => (
        <Space direction="vertical" size={0}>
          {record.user && <Text type="secondary">{record.user}</Text>}
          {record.machine && <Text type="secondary">{record.machine}</Text>}
        </Space>
      )
    },
    {
      title: 'Time',
      dataIndex: 'timestamp',
      key: 'timestamp',
      width: 120,
      render: (timestamp: string) => (
        <Text type="secondary">
          {format(new Date(timestamp), 'HH:mm:ss')}
        </Text>
      )
    }
  ];

  const successRate = stats ? Math.round(((stats.auth_attempts_today - stats.failed_attempts_today) / stats.auth_attempts_today) * 100) : 0;
  const userActivationRate = stats ? Math.round((stats.active_users / stats.total_users) * 100) : 0;
  const machineActivationRate = stats ? Math.round((stats.active_machines / stats.total_machines) * 100) : 0;

  return (
    <div>
      {/* Header with refresh button */}
      <div style={{ display: 'flex', justifyContent: 'space-between', alignItems: 'center', marginBottom: 24 }}>
        <div>
          <Title level={3} style={{ margin: 0 }}>System Overview</Title>
          <Text type="secondary">Real-time monitoring of your 2FA authentication system</Text>
        </div>
        <Button 
          icon={<ReloadOutlined />} 
          loading={statsLoading || activityLoading}
          onClick={() => {
            refetchStats();
            refetchActivity();
          }}
        >
          Refresh
        </Button>
      </div>

      {/* Key Metrics Cards */}
      <Row gutter={[16, 16]} style={{ marginBottom: 24 }}>
        <Col xs={24} sm={12} lg={6}>
          <Card>
            <Statistic
              title="Total Users"
              value={stats?.total_users || 0}
              prefix={<UserOutlined />}
              valueStyle={{ color: '#1890ff' }}
            />
            <div style={{ marginTop: 8 }}>
              <Text type="secondary">{stats?.active_users || 0} active today</Text>
            </div>
          </Card>
        </Col>
        
        <Col xs={24} sm={12} lg={6}>
          <Card>
            <Statistic
              title="Total Machines"
              value={stats?.total_machines || 0}
              prefix={<DesktopOutlined />}
              valueStyle={{ color: '#52c41a' }}
            />
            <div style={{ marginTop: 8 }}>
              <Text type="secondary">{stats?.active_machines || 0} online</Text>
            </div>
          </Card>
        </Col>

        <Col xs={24} sm={12} lg={6}>
          <Card>
            <Statistic
              title="Auth Attempts Today"
              value={stats?.auth_attempts_today || 0}
              prefix={<CheckCircleOutlined />}
              valueStyle={{ color: '#faad14' }}
            />
            <div style={{ marginTop: 8 }}>
              <Text type={stats?.failed_attempts_today ? 'danger' : 'secondary'}>
                {stats?.failed_attempts_today || 0} failed
              </Text>
            </div>
          </Card>
        </Col>

        <Col xs={24} sm={12} lg={6}>
          <Card>
            <Statistic
              title="Locked Accounts"
              value={stats?.locked_accounts || 0}
              prefix={<LockOutlined />}
              valueStyle={{ color: stats?.locked_accounts ? '#ff4d4f' : '#52c41a' }}
            />
            <div style={{ marginTop: 8 }}>
              <Text type="secondary">{stats?.totp_setups_today || 0} new setups today</Text>
            </div>
          </Card>
        </Col>
      </Row>

      {/* System Health Indicators */}
      <Row gutter={[16, 16]} style={{ marginBottom: 24 }}>
        <Col xs={24} lg={8}>
          <Card title="Authentication Success Rate" size="small">
            <Progress
              type="circle"
              percent={successRate}
              strokeColor={{
                '0%': successRate < 80 ? '#ff4d4f' : '#52c41a',
                '100%': successRate < 80 ? '#ff7875' : '#73d13d',
              }}
              format={(percent) => `${percent}%`}
            />
            <div style={{ textAlign: 'center', marginTop: 16 }}>
              <Text type="secondary">
                {stats?.auth_attempts_today || 0} attempts today
              </Text>
            </div>
          </Card>
        </Col>

        <Col xs={24} lg={8}>
          <Card title="User Activation Rate" size="small">
            <Progress
              type="circle"
              percent={userActivationRate}
              strokeColor={{
                '0%': '#1890ff',
                '100%': '#52c41a',
              }}
              format={(percent) => `${percent}%`}
            />
            <div style={{ textAlign: 'center', marginTop: 16 }}>
              <Text type="secondary">
                {stats?.active_users || 0} of {stats?.total_users || 0} users
              </Text>
            </div>
          </Card>
        </Col>

        <Col xs={24} lg={8}>
          <Card title="Machine Online Rate" size="small">
            <Progress
              type="circle"
              percent={machineActivationRate}
              strokeColor={{
                '0%': '#faad14',
                '100%': '#52c41a',
              }}
              format={(percent) => `${percent}%`}
            />
            <div style={{ textAlign: 'center', marginTop: 16 }}>
              <Text type="secondary">
                {stats?.active_machines || 0} of {stats?.total_machines || 0} machines
              </Text>
            </div>
          </Card>
        </Col>
      </Row>

      {/* Alerts */}
      {stats?.locked_accounts && stats.locked_accounts > 0 && (
        <Alert
          message="Security Alert"
          description={`${stats.locked_accounts} user account(s) are currently locked due to failed authentication attempts.`}
          type="warning"
          showIcon
          action={
            <Button size="small" type="primary">
              View Locked Accounts
            </Button>
          }
          style={{ marginBottom: 24 }}
        />
      )}

      {/* Recent Activity */}
      <Card 
        title="Recent Activity" 
        extra={
          <Button type="text" icon={<EyeOutlined />}>
            View All
          </Button>
        }
      >
        <Table
          dataSource={recentActivity && recentActivity.length > 0 ? recentActivity : mockRecentActivity}
          columns={activityColumns}
          pagination={false}
          size="middle"
          showHeader={false}
          rowKey="id"
          loading={activityLoading}
        />
      </Card>

      <Divider />

      {/* Quick 2FA Testing */}
      <QuickTest2FA />

      {/* Quick Actions */}
      <Card title="Quick Actions" size="small">
        <Row gutter={[16, 16]}>
          <Col xs={24} sm={8}>
            <Button type="primary" block>
              View All Users
            </Button>
          </Col>
          <Col xs={24} sm={8}>
            <Button type="default" block>
              Manage Machines
            </Button>
          </Col>
          <Col xs={24} sm={8}>
            <Button type="default" block>
              System Settings
            </Button>
          </Col>
        </Row>
      </Card>
    </div>
  );
};