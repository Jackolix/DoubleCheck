import React from 'react';
import {
  Card,
  Table,
  Button,
  Space,
  Tag,
  Typography,
  App,
  Spin,
  Alert,
  Tooltip
} from 'antd';
import {
  DeleteOutlined,
  EyeOutlined,
  EyeInvisibleOutlined,
  SecurityScanOutlined,
  MobileOutlined,
  KeyOutlined,
  ExclamationCircleOutlined,
  CloudDownloadOutlined,
  CloudOutlined,
  ClockCircleOutlined
} from '@ant-design/icons';
import { useMutation, useQuery, useQueryClient } from '@tanstack/react-query';
import apiService from '../services/api';
import type { TwoFAMethod } from '../types/api';

const { Title, Text } = Typography;
// Use App hook for context-aware modals

interface User2FAManagerProps {
  userId: string;
  userName?: string;
}

const getMethodIcon = (methodType: string) => {
  switch (methodType) {
    case 'totp':
      return <MobileOutlined style={{ color: '#1890ff' }} />;
    case 'yubikey_oath':
      return <KeyOutlined style={{ color: '#722ed1' }} />;
    default:
      return <SecurityScanOutlined style={{ color: '#666' }} />;
  }
};

const getMethodTypeName = (methodType: string) => {
  switch (methodType) {
    case 'totp':
      return 'Smartphone TOTP';
    case 'yubikey_oath':
      return 'YubiKey OATH';
    case 'yubikey':
      return 'YubiKey OTP';
    case 'backup_code':
      return 'Backup Codes';
    default:
      return methodType.toUpperCase();
  }
};

export const User2FAManager: React.FC<User2FAManagerProps> = ({ userId, userName }) => {
  const queryClient = useQueryClient();
  const { modal, message } = App.useApp();

  // Fetch 2FA methods
  const { data: methodsResponse, isLoading, error } = useQuery({
    queryKey: ['user-2fa-methods', userId],
    queryFn: () => apiService.getUser2FAMethods(userId),
  });

  // Delete method mutation
  const deleteMutation = useMutation({
    mutationFn: ({ methodId }: { methodId: string }) => 
      apiService.deleteUser2FAMethod(userId, methodId),
    onSuccess: () => {
      message.success('2FA method deleted successfully');
      queryClient.invalidateQueries({ queryKey: ['user-2fa-methods', userId] });
    },
    onError: () => {
      message.error('Failed to delete 2FA method');
    },
  });

  // Enable/disable method mutations
  const enableMutation = useMutation({
    mutationFn: ({ methodId }: { methodId: string }) => 
      apiService.enableUser2FAMethod(userId, methodId),
    onSuccess: () => {
      message.success('2FA method enabled successfully');
      queryClient.invalidateQueries({ queryKey: ['user-2fa-methods', userId] });
    },
    onError: () => {
      message.error('Failed to enable 2FA method');
    },
  });

  const disableMutation = useMutation({
    mutationFn: ({ methodId }: { methodId: string }) =>
      apiService.disableUser2FAMethod(userId, methodId),
    onSuccess: () => {
      message.success('2FA method disabled successfully');
      queryClient.invalidateQueries({ queryKey: ['user-2fa-methods', userId] });
    },
    onError: () => {
      message.error('Failed to disable 2FA method');
    },
  });

  // Offline cache mutations
  const enableOfflineCacheMutation = useMutation({
    mutationFn: ({ methodId }: { methodId: string }) =>
      apiService.enableOfflineCache(userId, methodId),
    onSuccess: () => {
      message.success('Offline cache enabled successfully');
      queryClient.invalidateQueries({ queryKey: ['user-2fa-methods', userId] });
    },
    onError: (error: any) => {
      message.error(error.response?.data?.error || 'Failed to enable offline cache');
    },
  });

  const disableOfflineCacheMutation = useMutation({
    mutationFn: ({ methodId }: { methodId: string }) =>
      apiService.disableOfflineCache(userId, methodId),
    onSuccess: () => {
      message.success('Offline cache disabled successfully');
      queryClient.invalidateQueries({ queryKey: ['user-2fa-methods', userId] });
    },
    onError: (error: any) => {
      message.error(error.response?.data?.error || 'Failed to disable offline cache');
    },
  });

  // Local secret storage mutations
  const enableLocalSecretMutation = useMutation({
    mutationFn: ({ methodId }: { methodId: string }) =>
      apiService.enableLocalSecretStorage(userId, methodId),
    onSuccess: () => {
      message.success('Local secret storage enabled successfully');
      queryClient.invalidateQueries({ queryKey: ['user-2fa-methods', userId] });
    },
    onError: (error: any) => {
      message.error(error.response?.data?.error || 'Failed to enable local secret storage');
    },
  });

  const disableLocalSecretMutation = useMutation({
    mutationFn: ({ methodId }: { methodId: string }) =>
      apiService.disableLocalSecretStorage(userId, methodId),
    onSuccess: () => {
      message.success('Local secret storage disabled successfully');
      queryClient.invalidateQueries({ queryKey: ['user-2fa-methods', userId] });
    },
    onError: (error: any) => {
      message.error(error.response?.data?.error || 'Failed to disable local secret storage');
    },
  });

  const handleDelete = (method: TwoFAMethod) => {
    modal.confirm({
      title: 'Delete 2FA Method',
      icon: <ExclamationCircleOutlined />,
      content: (
        <div>
          <p>Are you sure you want to delete this 2FA method?</p>
          <div style={{ marginTop: '12px', padding: '8px', backgroundColor: '#f5f5f5', borderRadius: '4px' }}>
            <Text strong>{method.name}</Text>
            <br />
            <Text type="secondary">{getMethodTypeName(method.method_type)}</Text>
          </div>
          <Alert
            message="Warning"
            description="This action cannot be undone. The user will need to set up 2FA again."
            type="warning"
            style={{ marginTop: '12px' }}
            showIcon
          />
        </div>
      ),
      okText: 'Delete',
      okType: 'danger',
      cancelText: 'Cancel',
      onOk: () => deleteMutation.mutate({ methodId: method.id }),
    });
  };

  const handleToggleEnabled = (method: TwoFAMethod) => {
    const action = method.is_enabled ? 'disable' : 'enable';
    const mutation = method.is_enabled ? disableMutation : enableMutation;

    modal.confirm({
      title: `${action.charAt(0).toUpperCase() + action.slice(1)} 2FA Method`,
      content: `Are you sure you want to ${action} this 2FA method?`,
      onOk: () => mutation.mutate({ methodId: method.id }),
    });
  };

  const handleToggleOfflineCache = (method: TwoFAMethod) => {
    if (method.method_type !== 'totp') {
      message.warning('Offline cache is only available for TOTP methods');
      return;
    }

    const action = method.allow_offline_cache ? 'disable' : 'enable';
    const mutation = method.allow_offline_cache ? disableOfflineCacheMutation : enableOfflineCacheMutation;

    modal.confirm({
      title: `${action.charAt(0).toUpperCase() + action.slice(1)} Offline Cache`,
      icon: <ClockCircleOutlined />,
      content: (
        <div>
          <p>Are you sure you want to {action} 72-hour offline cache for this method?</p>
          {!method.allow_offline_cache && (
            <Alert
              message="Offline Cache"
              description="Pre-computed OTP codes will be cached on the client for 72 hours, allowing offline authentication. This is more secure than storing the secret."
              type="info"
              style={{ marginTop: '12px' }}
              showIcon
            />
          )}
        </div>
      ),
      onOk: () => mutation.mutate({ methodId: method.id }),
    });
  };

  const handleToggleLocalSecret = (method: TwoFAMethod) => {
    if (method.method_type !== 'totp') {
      message.warning('Local secret storage is only available for TOTP methods');
      return;
    }

    const action = method.allow_local_secret_storage ? 'disable' : 'enable';
    const mutation = method.allow_local_secret_storage ? disableLocalSecretMutation : enableLocalSecretMutation;

    modal.confirm({
      title: `${action.charAt(0).toUpperCase() + action.slice(1)} Local Secret Storage`,
      icon: <CloudDownloadOutlined />,
      content: (
        <div>
          <p>Are you sure you want to {action} local secret storage for this method?</p>
          {!method.allow_local_secret_storage && (
            <Alert
              message="Security Notice"
              description="The TOTP secret will be stored locally on machines for indefinite offline validation. This is less secure but provides unlimited offline access."
              type="warning"
              style={{ marginTop: '12px' }}
              showIcon
            />
          )}
        </div>
      ),
      onOk: () => mutation.mutate({ methodId: method.id }),
    });
  };

  const columns = [
    {
      title: 'Method',
      key: 'method',
      render: (record: TwoFAMethod) => (
        <Space>
          {getMethodIcon(record.method_type)}
          <div>
            <div style={{ fontWeight: 'bold' }}>{record.name}</div>
            <Text type="secondary" style={{ fontSize: '12px' }}>
              {getMethodTypeName(record.method_type)}
            </Text>
          </div>
        </Space>
      ),
    },
    {
      title: 'Status',
      key: 'status',
      render: (record: TwoFAMethod) => (
        <Space direction="vertical" size="small">
          <Tag color={record.is_enabled ? 'green' : 'red'}>
            {record.is_enabled ? 'Enabled' : 'Disabled'}
          </Tag>
          {record.is_primary && <Tag color="blue">Primary</Tag>}
        </Space>
      ),
    },
    {
      title: 'Offline',
      key: 'offline',
      render: (record: TwoFAMethod) => {
        if (record.method_type !== 'totp') {
          return <Text type="secondary">N/A</Text>;
        }
        return (
          <Space direction="vertical" size="small">
            <Tooltip title="72-hour pre-computed OTP cache">
              <Tag color={record.allow_offline_cache ? 'blue' : 'default'} style={{ margin: 0 }}>
                Cache: {record.allow_offline_cache ? 'On' : 'Off'}
              </Tag>
            </Tooltip>
            <Tooltip title="Indefinite local TOTP secret storage">
              <Tag color={record.allow_local_secret_storage ? 'cyan' : 'default'} style={{ margin: 0 }}>
                Secret: {record.allow_local_secret_storage ? 'On' : 'Off'}
              </Tag>
            </Tooltip>
          </Space>
        );
      },
    },
    {
      title: 'Created',
      dataIndex: 'created_at',
      key: 'created_at',
      render: (date: string) => new Date(date).toLocaleDateString(),
    },
    {
      title: 'Last Updated',
      dataIndex: 'updated_at',
      key: 'updated_at',
      render: (date: string) => new Date(date).toLocaleDateString(),
    },
    {
      title: 'Actions',
      key: 'actions',
      render: (record: TwoFAMethod) => (
        <Space>
          <Tooltip title={record.is_enabled ? 'Disable method' : 'Enable method'}>
            <Button
              size="small"
              icon={record.is_enabled ? <EyeInvisibleOutlined /> : <EyeOutlined />}
              onClick={() => handleToggleEnabled(record)}
              loading={enableMutation.isPending || disableMutation.isPending}
            />
          </Tooltip>
          {record.method_type === 'totp' && (
            <>
              <Tooltip title={record.allow_offline_cache ? 'Disable 72h cache' : 'Enable 72h cache'}>
                <Button
                  size="small"
                  icon={<ClockCircleOutlined />}
                  onClick={() => handleToggleOfflineCache(record)}
                  loading={enableOfflineCacheMutation.isPending || disableOfflineCacheMutation.isPending}
                  type={record.allow_offline_cache ? 'primary' : 'default'}
                />
              </Tooltip>
              <Tooltip title={record.allow_local_secret_storage ? 'Disable local secret' : 'Enable local secret'}>
                <Button
                  size="small"
                  icon={<CloudDownloadOutlined />}
                  onClick={() => handleToggleLocalSecret(record)}
                  loading={enableLocalSecretMutation.isPending || disableLocalSecretMutation.isPending}
                  type={record.allow_local_secret_storage ? 'primary' : 'default'}
                />
              </Tooltip>
            </>
          )}
          <Tooltip title="Delete method">
            <Button
              size="small"
              danger
              icon={<DeleteOutlined />}
              onClick={() => handleDelete(record)}
              loading={deleteMutation.isPending}
            />
          </Tooltip>
        </Space>
      ),
    },
  ];

  if (isLoading) {
    return (
      <Card>
        <div style={{ textAlign: 'center', padding: '40px' }}>
          <Spin size="large" />
          <div style={{ marginTop: '16px' }}>Loading 2FA methods...</div>
        </div>
      </Card>
    );
  }

  if (error) {
    return (
      <Card>
        <Alert
          message="Error Loading 2FA Methods"
          description="Failed to load user's 2FA methods. Please try again."
          type="error"
          showIcon
        />
      </Card>
    );
  }

  const methods: TwoFAMethod[] = methodsResponse?.methods || [];

  return (
    <Card
      title={
        <Space>
          <SecurityScanOutlined />
          <span>2FA Methods{userName ? ` for ${userName}` : ''}</span>
        </Space>
      }
      extra={
        methods.length > 0 && (
          <Text type="secondary">{methods.length} method{methods.length !== 1 ? 's' : ''}</Text>
        )
      }
    >
      {methods.length === 0 ? (
        <div style={{ textAlign: 'center', padding: '40px' }}>
          <SecurityScanOutlined style={{ fontSize: '48px', color: '#d9d9d9', marginBottom: '16px' }} />
          <Title level={4} type="secondary">No 2FA Methods</Title>
          <Text type="secondary">
            This user has no 2FA methods configured. They will need to set up 2FA when logging in.
          </Text>
        </div>
      ) : (
        <Table
          columns={columns}
          dataSource={methods}
          rowKey="id"
          pagination={false}
          size="middle"
        />
      )}

      {methods.length > 0 && (
        <Alert
          message="2FA Management"
          description={
            <div>
              <p><strong>Delete:</strong> Permanently removes the 2FA method. User will need to set up 2FA again.</p>
              <p><strong>Disable/Enable:</strong> Temporarily disables/enables the 2FA method without deleting it.</p>
              <p><strong>Offline Storage:</strong> (TOTP only) Allows the TOTP secret to be stored locally on machines for indefinite offline validation. Less secure but provides unlimited offline access.</p>
            </div>
          }
          type="info"
          style={{ marginTop: '16px' }}
          showIcon
        />
      )}
    </Card>
  );
};