import React from 'react';
import {
  Card,
  Space,
  Button,
  Typography,
  Tag,
  Descriptions,
  Row,
  Col,
  Alert,
  Spin,
  Switch,
  Modal,
  message
} from 'antd';
import {
  ArrowLeftOutlined,
  UserOutlined,
  EditOutlined,
  ExclamationCircleOutlined
} from '@ant-design/icons';
import { useQuery, useMutation, useQueryClient } from '@tanstack/react-query';
import { useParams, useNavigate } from 'react-router-dom';
import { format } from 'date-fns';
import { User2FAManager } from '../../components/User2FAManager';
import apiService from '../../services/api';

const { Title, Text } = Typography;

export const UserDetail: React.FC = () => {
  const { userId } = useParams<{ userId: string }>();
  const navigate = useNavigate();
  const queryClient = useQueryClient();

  const { data: user, isLoading, error } = useQuery({
    queryKey: ['user', userId],
    queryFn: () => apiService.getUserById(userId!),
    enabled: !!userId,
  });

  const enableLocalSecretMutation = useMutation({
    mutationFn: () => apiService.enableUserLocalSecretStorage(userId!),
    onSuccess: () => {
      message.success('Local secret storage enabled for user');
      queryClient.invalidateQueries({ queryKey: ['user', userId] });
    },
    onError: (error: any) => {
      message.error(error.response?.data?.message || 'Failed to enable local secret storage');
    },
  });

  const disableLocalSecretMutation = useMutation({
    mutationFn: () => apiService.disableUserLocalSecretStorage(userId!),
    onSuccess: () => {
      message.success('Local secret storage disabled for user');
      queryClient.invalidateQueries({ queryKey: ['user', userId] });
    },
    onError: (error: any) => {
      message.error(error.response?.data?.message || 'Failed to disable local secret storage');
    },
  });

  const handleLocalSecretToggle = (checked: boolean) => {
    if (checked) {
      enableLocalSecretMutation.mutate();
    } else {
      Modal.confirm({
        title: 'Disable Local Secret Storage',
        icon: <ExclamationCircleOutlined />,
        content: (
          <div>
            <p>This will disable local secret storage for this user and all their 2FA methods.</p>
            <p>Any locally stored secrets on client machines will be cleaned up on next authentication.</p>
          </div>
        ),
        onOk: () => {
          disableLocalSecretMutation.mutate();
        },
      });
    }
  };

  if (isLoading) {
    return (
      <div style={{ textAlign: 'center', padding: '50px' }}>
        <Spin size="large" />
        <div style={{ marginTop: '16px' }}>Loading user details...</div>
      </div>
    );
  }

  if (error || !user) {
    return (
      <div style={{ padding: '24px' }}>
        <Alert
          message="User Not Found"
          description="The requested user could not be found."
          type="error"
          showIcon
          action={
            <Button type="primary" onClick={() => navigate('/users')}>
              Back to Users
            </Button>
          }
        />
      </div>
    );
  }

  const displayName = user.display_name || user.username;
  const fullUsername = user.domain ? `${user.username}@${user.domain}` : user.username;

  return (
    <div style={{ padding: '24px' }}>
      {/* Header */}
      <div style={{ marginBottom: '24px' }}>
        <Space size="large" style={{ width: '100%', justifyContent: 'space-between' }}>
          <Space>
            <Button 
              icon={<ArrowLeftOutlined />} 
              onClick={() => navigate('/users')}
            >
              Back to Users
            </Button>
            <div>
              <Title level={3} style={{ margin: 0 }}>
                <UserOutlined style={{ marginRight: '8px' }} />
                {displayName}
              </Title>
              <Text type="secondary">{fullUsername}</Text>
            </div>
          </Space>
          <Button type="primary" icon={<EditOutlined />}>
            Edit User
          </Button>
        </Space>
      </div>

      <Row gutter={[24, 24]}>
        {/* User Information */}
        <Col xs={24} lg={12}>
          <Card title="User Information" size="small">
            <Descriptions column={1} size="small">
              <Descriptions.Item label="Username">
                {user.username}
              </Descriptions.Item>
              <Descriptions.Item label="Domain">
                {user.domain || <Text type="secondary">No domain</Text>}
              </Descriptions.Item>
              <Descriptions.Item label="Display Name">
                {user.display_name || <Text type="secondary">Not set</Text>}
              </Descriptions.Item>
              <Descriptions.Item label="Email">
                {user.email || <Text type="secondary">Not set</Text>}
              </Descriptions.Item>
              <Descriptions.Item label="Status">
                <Tag color={user.is_enabled ? 'green' : 'red'}>
                  {user.is_enabled ? 'Enabled' : 'Disabled'}
                </Tag>
              </Descriptions.Item>
              <Descriptions.Item label="2FA Required">
                <Tag color={user.require_2fa ? 'blue' : 'default'}>
                  {user.require_2fa ? 'Required' : 'Optional'}
                </Tag>
              </Descriptions.Item>
              <Descriptions.Item label="Allow Local Secret Storage">
                <Space>
                  <Switch
                    checked={user.allow_local_secret_storage ?? true}
                    onChange={handleLocalSecretToggle}
                    checkedChildren="Allowed"
                    unCheckedChildren="Disabled"
                    loading={enableLocalSecretMutation.isPending || disableLocalSecretMutation.isPending}
                  />
                  {!(user.allow_local_secret_storage ?? true) && (
                    <Text type="secondary" style={{ fontSize: '12px' }}>
                      (Local secret storage disabled for this user)
                    </Text>
                  )}
                </Space>
              </Descriptions.Item>
              {user.locked_until && (
                <Descriptions.Item label="Locked Until">
                  <Tag color="red">
                    {format(new Date(user.locked_until), 'PPp')}
                  </Tag>
                </Descriptions.Item>
              )}
              <Descriptions.Item label="Created">
                {format(new Date(user.created_at), 'PPp')}
              </Descriptions.Item>
              <Descriptions.Item label="Last Updated">
                {format(new Date(user.updated_at), 'PPp')}
              </Descriptions.Item>
              {user.sync_source && (
                <Descriptions.Item label="Sync Source">
                  <Tag>{user.sync_source}</Tag>
                </Descriptions.Item>
              )}
            </Descriptions>
          </Card>
        </Col>

        {/* Account Status */}
        <Col xs={24} lg={12}>
          <Card title="Account Status" size="small">
            <Space direction="vertical" style={{ width: '100%' }}>
              {!user.is_enabled && (
                <Alert
                  message="Account Disabled"
                  description="This account is currently disabled and cannot be used for authentication."
                  type="warning"
                  showIcon
                />
              )}
              
              {user.locked_until && new Date(user.locked_until) > new Date() && (
                <Alert
                  message="Account Locked"
                  description={`Account is locked until ${format(new Date(user.locked_until), 'PPp')}`}
                  type="error"
                  showIcon
                />
              )}

              {user.require_2fa && (
                <Alert
                  message="2FA Required"
                  description="This user must set up two-factor authentication before logging in."
                  type="info"
                  showIcon
                />
              )}

              <div style={{ 
                padding: '16px', 
                border: '1px solid var(--ant-color-border)', 
                borderRadius: '6px',
                backgroundColor: 'var(--ant-color-bg-container)'
              }}>
                <Text strong>Quick Actions:</Text>
                <div style={{ marginTop: '8px' }}>
                  <Space wrap>
                    <Button size="small" type={user.is_enabled ? 'default' : 'primary'}>
                      {user.is_enabled ? 'Disable Account' : 'Enable Account'}
                    </Button>
                    {user.locked_until && new Date(user.locked_until) > new Date() && (
                      <Button size="small" type="primary">
                        Unlock Account
                      </Button>
                    )}
                    <Button size="small">
                      Reset Password
                    </Button>
                  </Space>
                </div>
              </div>
            </Space>
          </Card>
        </Col>

        {/* 2FA Management */}
        <Col xs={24}>
          <User2FAManager userId={user.id} userName={displayName} />
        </Col>
      </Row>
    </div>
  );
};