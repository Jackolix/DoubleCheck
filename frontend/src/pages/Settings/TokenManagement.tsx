import React, { useState } from 'react';
import {
  Card,
  Table,
  Button,
  Space,
  Tag,
  Typography,
  Modal,
  Form,
  Input,
  InputNumber,
  Switch,
  DatePicker,
  message,
  Tooltip,
  Popconfirm,
  Alert,
  Tabs,
  Row,
  Col
} from 'antd';
import {
  PlusOutlined,
  KeyOutlined,
  DeleteOutlined,
  EditOutlined,
  CopyOutlined,
  ExclamationCircleOutlined,
  ClockCircleOutlined,
  CheckCircleOutlined,
  StopOutlined
} from '@ant-design/icons';
import { useQuery, useMutation, useQueryClient } from '@tanstack/react-query';
import { format, formatDistance, isAfter } from 'date-fns';
import apiService from '../../services/api';
import dayjs from 'dayjs';

const { Title, Text } = Typography;

interface DeployToken {
  id: string;
  name: string;
  used_count: number;
  max_uses: number | null;
  expires_at: string | null;
  is_enabled: boolean;
  created_by: string;
  created_at: string;
  token?: string;
}

interface ManualToken {
  id: string;
  machine_guid: string;
  expires_at: string | null;
  is_used: boolean;
  used_at: string | null;
  created_by: string;
  created_at: string;
  token?: string;
}

export const TokenManagement: React.FC = () => {
  const [deployTokenModalVisible, setDeployTokenModalVisible] = useState(false);
  const [manualTokenModalVisible, setManualTokenModalVisible] = useState(false);
  const [editingDeployToken, setEditingDeployToken] = useState<DeployToken | null>(null);
  const [deployTokenForm] = Form.useForm();
  const [manualTokenForm] = Form.useForm();
  const [newTokenVisible, setNewTokenVisible] = useState<{ type: 'deploy' | 'manual'; token: string } | null>(null);
  const queryClient = useQueryClient();

  const { data: deployTokens, isLoading: deployTokensLoading } = useQuery({
    queryKey: ['deploy-tokens'],
    queryFn: apiService.getDeployTokens,
  });

  const { data: manualTokens, isLoading: manualTokensLoading } = useQuery({
    queryKey: ['manual-tokens'],
    queryFn: apiService.getManualTokens,
  });

  const createDeployTokenMutation = useMutation({
    mutationFn: apiService.createDeployToken,
    onSuccess: (data) => {
      queryClient.invalidateQueries({ queryKey: ['deploy-tokens'] });
      message.success('Deploy token created successfully');
      setDeployTokenModalVisible(false);
      deployTokenForm.resetFields();
      if (data.token) {
        setNewTokenVisible({ type: 'deploy', token: data.token });
      }
    },
    onError: () => {
      message.error('Failed to create deploy token');
    },
  });

  const updateDeployTokenMutation = useMutation({
    mutationFn: ({ id, updates }: { id: string; updates: any }) =>
      apiService.updateDeployToken(id, updates),
    onSuccess: () => {
      queryClient.invalidateQueries({ queryKey: ['deploy-tokens'] });
      message.success('Deploy token updated successfully');
      setDeployTokenModalVisible(false);
      setEditingDeployToken(null);
      deployTokenForm.resetFields();
    },
    onError: () => {
      message.error('Failed to update deploy token');
    },
  });

  const deleteDeployTokenMutation = useMutation({
    mutationFn: apiService.deleteDeployToken,
    onSuccess: () => {
      queryClient.invalidateQueries({ queryKey: ['deploy-tokens'] });
      message.success('Deploy token deleted successfully');
    },
    onError: () => {
      message.error('Failed to delete deploy token');
    },
  });

  const createManualTokenMutation = useMutation({
    mutationFn: apiService.createManualToken,
    onSuccess: (data) => {
      queryClient.invalidateQueries({ queryKey: ['manual-tokens'] });
      message.success('Manual token created successfully');
      setManualTokenModalVisible(false);
      manualTokenForm.resetFields();
      if (data.token) {
        setNewTokenVisible({ type: 'manual', token: data.token });
      }
    },
    onError: () => {
      message.error('Failed to create manual token');
    },
  });

  const deleteManualTokenMutation = useMutation({
    mutationFn: apiService.deleteManualToken,
    onSuccess: () => {
      queryClient.invalidateQueries({ queryKey: ['manual-tokens'] });
      message.success('Manual token deleted successfully');
    },
    onError: () => {
      message.error('Failed to delete manual token');
    },
  });

  const handleCreateDeployToken = async () => {
    try {
      const values = await deployTokenForm.validateFields();
      const tokenData = {
        ...values,
        expires_at: values.expires_at ? values.expires_at.toISOString() : null,
      };
      createDeployTokenMutation.mutate(tokenData);
    } catch (error) {
      console.error('Form validation failed:', error);
    }
  };

  const handleEditDeployToken = (token: DeployToken) => {
    setEditingDeployToken(token);
    deployTokenForm.setFieldsValue({
      name: token.name,
      max_uses: token.max_uses,
      expires_at: token.expires_at ? dayjs(token.expires_at) : null,
      is_enabled: token.is_enabled,
    });
    setDeployTokenModalVisible(true);
  };

  const handleUpdateDeployToken = async () => {
    try {
      const values = await deployTokenForm.validateFields();
      const updates = {
        ...values,
        expires_at: values.expires_at ? values.expires_at.toISOString() : null,
      };
      updateDeployTokenMutation.mutate({ id: editingDeployToken!.id, updates });
    } catch (error) {
      console.error('Form validation failed:', error);
    }
  };

  const handleCreateManualToken = async () => {
    try {
      const values = await manualTokenForm.validateFields();
      const tokenData = {
        ...values,
        expires_at: values.expires_at ? values.expires_at.toISOString() : null,
      };
      createManualTokenMutation.mutate(tokenData);
    } catch (error) {
      console.error('Form validation failed:', error);
    }
  };

  const copyToClipboard = (text: string) => {
    navigator.clipboard.writeText(text).then(() => {
      message.success('Token copied to clipboard');
    });
  };

  const getTokenStatus = (token: DeployToken | ManualToken) => {
    if ('is_used' in token && token.is_used) {
      return { color: 'success', text: 'Used', icon: <CheckCircleOutlined /> };
    }
    if ('is_enabled' in token && !token.is_enabled) {
      return { color: 'default', text: 'Disabled', icon: <StopOutlined /> };
    }
    if (token.expires_at && isAfter(new Date(), new Date(token.expires_at))) {
      return { color: 'error', text: 'Expired', icon: <ExclamationCircleOutlined /> };
    }
    return { color: 'processing', text: 'Active', icon: <CheckCircleOutlined /> };
  };

  const deployTokenColumns = [
    {
      title: 'Token Name',
      dataIndex: 'name',
      key: 'name',
      render: (name: string, record: DeployToken) => (
        <div>
          <Text strong>{name}</Text>
          <br />
          <Text type="secondary" style={{ fontSize: 11 }}>
            ID: {record.id}
          </Text>
        </div>
      ),
    },
    {
      title: 'Status',
      key: 'status',
      render: (_: any, record: DeployToken) => {
        const status = getTokenStatus(record);
        return (
          <Tag color={status.color} icon={status.icon}>
            {status.text}
          </Tag>
        );
      },
    },
    {
      title: 'Usage',
      key: 'usage',
      render: (_: any, record: DeployToken) => (
        <div>
          <Text>{record.used_count}</Text>
          {record.max_uses && <Text type="secondary"> / {record.max_uses}</Text>}
          <br />
          <Text type="secondary" style={{ fontSize: 11 }}>
            {record.max_uses ? 
              `${record.max_uses - record.used_count} remaining` : 
              'Unlimited'
            }
          </Text>
        </div>
      ),
    },
    {
      title: 'Expires',
      dataIndex: 'expires_at',
      key: 'expires_at',
      render: (date: string | null) => {
        if (!date) return <Text type="secondary">Never</Text>;
        const expiryDate = new Date(date);
        const isExpired = isAfter(new Date(), expiryDate);
        return (
          <Tooltip title={format(expiryDate, 'PPpp')}>
            <Text type={isExpired ? 'danger' : 'secondary'} style={{ fontSize: 12 }}>
              {isExpired ? 'Expired ' : ''}
              {formatDistance(expiryDate, new Date(), { addSuffix: true })}
            </Text>
          </Tooltip>
        );
      },
    },
    {
      title: 'Created',
      dataIndex: 'created_at',
      key: 'created_at',
      render: (date: string, record: DeployToken) => (
        <div>
          <Text style={{ fontSize: 12 }}>
            {format(new Date(date), 'MMM dd, yyyy')}
          </Text>
          <br />
          <Text type="secondary" style={{ fontSize: 11 }}>
            by {record.created_by}
          </Text>
        </div>
      ),
    },
    {
      title: 'Actions',
      key: 'actions',
      render: (_: any, record: DeployToken) => (
        <Space size="small">
          <Tooltip title="Edit Token">
            <Button
              type="text"
              size="small"
              icon={<EditOutlined />}
              onClick={() => handleEditDeployToken(record)}
            />
          </Tooltip>
          <Popconfirm
            title="Delete Deploy Token"
            description="Are you sure you want to delete this token?"
            onConfirm={() => deleteDeployTokenMutation.mutate(record.id)}
            okText="Delete"
            okType="danger"
            cancelText="Cancel"
          >
            <Tooltip title="Delete Token">
              <Button
                type="text"
                size="small"
                danger
                icon={<DeleteOutlined />}
              />
            </Tooltip>
          </Popconfirm>
        </Space>
      ),
    },
  ];

  const manualTokenColumns = [
    {
      title: 'Machine GUID',
      dataIndex: 'machine_guid',
      key: 'machine_guid',
      render: (guid: string, record: ManualToken) => (
        <div>
          <Text style={{ fontSize: 12, fontFamily: 'monospace' }}>
            {guid.substring(0, 8)}...
          </Text>
          <br />
          <Text type="secondary" style={{ fontSize: 11 }}>
            ID: {record.id}
          </Text>
        </div>
      ),
    },
    {
      title: 'Status',
      key: 'status',
      render: (_: any, record: ManualToken) => {
        const status = getTokenStatus(record);
        return (
          <Tag color={status.color} icon={status.icon}>
            {status.text}
          </Tag>
        );
      },
    },
    {
      title: 'Usage',
      key: 'usage',
      render: (_: any, record: ManualToken) => (
        <div>
          {record.is_used ? (
            <div>
              <Text type="success">Used</Text>
              <br />
              <Text type="secondary" style={{ fontSize: 11 }}>
                {record.used_at && formatDistance(new Date(record.used_at), new Date(), { addSuffix: true })}
              </Text>
            </div>
          ) : (
            <Text type="secondary">Not used</Text>
          )}
        </div>
      ),
    },
    {
      title: 'Expires',
      dataIndex: 'expires_at',
      key: 'expires_at',
      render: (date: string | null) => {
        if (!date) return <Text type="secondary">Never</Text>;
        const expiryDate = new Date(date);
        const isExpired = isAfter(new Date(), expiryDate);
        return (
          <Tooltip title={format(expiryDate, 'PPpp')}>
            <Text type={isExpired ? 'danger' : 'secondary'} style={{ fontSize: 12 }}>
              {isExpired ? 'Expired ' : ''}
              {formatDistance(expiryDate, new Date(), { addSuffix: true })}
            </Text>
          </Tooltip>
        );
      },
    },
    {
      title: 'Created',
      dataIndex: 'created_at',
      key: 'created_at',
      render: (date: string, record: ManualToken) => (
        <div>
          <Text style={{ fontSize: 12 }}>
            {format(new Date(date), 'MMM dd, yyyy')}
          </Text>
          <br />
          <Text type="secondary" style={{ fontSize: 11 }}>
            by {record.created_by}
          </Text>
        </div>
      ),
    },
    {
      title: 'Actions',
      key: 'actions',
      render: (_: any, record: ManualToken) => (
        <Space size="small">
          <Popconfirm
            title="Delete Manual Token"
            description="Are you sure you want to delete this token?"
            onConfirm={() => deleteManualTokenMutation.mutate(record.id)}
            okText="Delete"
            okType="danger"
            cancelText="Cancel"
          >
            <Tooltip title="Delete Token">
              <Button
                type="text"
                size="small"
                danger
                icon={<DeleteOutlined />}
              />
            </Tooltip>
          </Popconfirm>
        </Space>
      ),
    },
  ];

  return (
    <div style={{ padding: '24px', maxWidth: '1400px', margin: '0 auto' }}>
      <div style={{ marginBottom: '24px' }}>
        <Title level={2} style={{ margin: 0, display: 'flex', alignItems: 'center' }}>
          <KeyOutlined style={{ marginRight: '8px', color: '#1890ff' }} />
          Token Management
        </Title>
        <Text type="secondary">
          Manage deploy tokens for mass deployment and manual tokens for individual machines
        </Text>
      </div>

      <Tabs 
        defaultActiveKey="deploy" 
        size="large"
        items={[
          {
            key: 'deploy',
            label: (
              <span>
                <KeyOutlined />
                Deploy Tokens
              </span>
            ),
            children: (
              <Card>
                <div style={{ marginBottom: 16, display: 'flex', justifyContent: 'space-between', alignItems: 'center' }}>
                  <div>
                    <Text strong>Deploy Tokens</Text>
                    <br />
                    <Text type="secondary" style={{ fontSize: 12 }}>
                      Tokens for mass machine deployment via GPO/Intune
                    </Text>
                  </div>
                  <Button
                    type="primary"
                    icon={<PlusOutlined />}
                    onClick={() => {
                      setEditingDeployToken(null);
                      deployTokenForm.resetFields();
                      setDeployTokenModalVisible(true);
                    }}
                  >
                    Create Deploy Token
                  </Button>
                </div>

                <Table
                  columns={deployTokenColumns}
                  dataSource={deployTokens || []}
                  rowKey="id"
                  loading={deployTokensLoading}
                  pagination={{
                    showSizeChanger: true,
                    showQuickJumper: true,
                    showTotal: (total, range) =>
                      `${range[0]}-${range[1]} of ${total} tokens`,
                  }}
                />
              </Card>
            )
          },
          {
            key: 'manual',
            label: (
              <span>
                <ClockCircleOutlined />
                Manual Tokens
              </span>
            ),
            children: (
              <Card>
                <div style={{ marginBottom: 16, display: 'flex', justifyContent: 'space-between', alignItems: 'center' }}>
                  <div>
                    <Text strong>Manual Tokens</Text>
                    <br />
                    <Text type="secondary" style={{ fontSize: 12 }}>
                      Single-use tokens for specific machine registrations
                    </Text>
                  </div>
                  <Button
                    type="primary"
                    icon={<PlusOutlined />}
                    onClick={() => {
                      manualTokenForm.resetFields();
                      setManualTokenModalVisible(true);
                    }}
                  >
                    Create Manual Token
                  </Button>
                </div>

                <Table
                  columns={manualTokenColumns}
                  dataSource={manualTokens || []}
                  rowKey="id"
                  loading={manualTokensLoading}
                  pagination={{
                    showSizeChanger: true,
                    showQuickJumper: true,
                    showTotal: (total, range) =>
                      `${range[0]}-${range[1]} of ${total} tokens`,
                  }}
                />
              </Card>
            )
          }
        ]}
      />

      {/* Deploy Token Modal */}
      <Modal
        title={editingDeployToken ? 'Edit Deploy Token' : 'Create Deploy Token'}
        open={deployTokenModalVisible}
        onOk={editingDeployToken ? handleUpdateDeployToken : handleCreateDeployToken}
        onCancel={() => {
          setDeployTokenModalVisible(false);
          setEditingDeployToken(null);
        }}
        confirmLoading={createDeployTokenMutation.isPending || updateDeployTokenMutation.isPending}
        width={600}
      >
        <Form
          form={deployTokenForm}
          layout="vertical"
          style={{ marginTop: 20 }}
        >
          <Form.Item
            label="Token Name"
            name="name"
            rules={[{ required: true, message: 'Token name is required' }]}
          >
            <Input placeholder="e.g., HR Department Deployment" />
          </Form.Item>

          <Row gutter={16}>
            <Col span={12}>
              <Form.Item
                label="Max Uses"
                name="max_uses"
                help="Leave empty for unlimited uses"
              >
                <InputNumber
                  style={{ width: '100%' }}
                  min={1}
                  placeholder="Unlimited"
                />
              </Form.Item>
            </Col>
            <Col span={12}>
              <Form.Item
                label="Expires At"
                name="expires_at"
                help="Leave empty for no expiration"
              >
                <DatePicker
                  style={{ width: '100%' }}
                  showTime
                  placeholder="No expiration"
                />
              </Form.Item>
            </Col>
          </Row>

          <Form.Item
            label="Enabled"
            name="is_enabled"
            valuePropName="checked"
            initialValue={true}
          >
            <Switch checkedChildren="Yes" unCheckedChildren="No" />
          </Form.Item>
        </Form>
      </Modal>

      {/* Manual Token Modal */}
      <Modal
        title="Create Manual Token"
        open={manualTokenModalVisible}
        onOk={handleCreateManualToken}
        onCancel={() => setManualTokenModalVisible(false)}
        confirmLoading={createManualTokenMutation.isPending}
        width={600}
      >
        <Form
          form={manualTokenForm}
          layout="vertical"
          style={{ marginTop: 20 }}
        >
          <Form.Item
            label="Machine GUID"
            name="machine_guid"
            rules={[
              { required: true, message: 'Machine GUID is required' },
              { 
                pattern: /^[0-9a-fA-F]{8}-[0-9a-fA-F]{4}-[0-9a-fA-F]{4}-[0-9a-fA-F]{4}-[0-9a-fA-F]{12}$/,
                message: 'Please enter a valid GUID format'
              }
            ]}
          >
            <Input placeholder="e.g., a1b2c3d4-e5f6-7890-abcd-ef1234567890" />
          </Form.Item>

          <Form.Item
            label="Expires At"
            name="expires_at"
            help="Leave empty for no expiration"
          >
            <DatePicker
              style={{ width: '100%' }}
              showTime
              placeholder="No expiration"
            />
          </Form.Item>
        </Form>
      </Modal>

      {/* New Token Display Modal */}
      <Modal
        title={`New ${newTokenVisible?.type === 'deploy' ? 'Deploy' : 'Manual'} Token Created`}
        open={!!newTokenVisible}
        onCancel={() => setNewTokenVisible(null)}
        footer={[
          <Button key="close" onClick={() => setNewTokenVisible(null)}>
            Close
          </Button>
        ]}
        width={600}
      >
        {newTokenVisible && (
          <div style={{ textAlign: 'center' }}>
            <Alert
              message="Important: Save this token now!"
              description="This token will not be shown again. Make sure to copy and save it in a secure location."
              type="warning"
              showIcon
              style={{ marginBottom: 24 }}
            />
            
            <div style={{ 
              padding: '16px', 
              backgroundColor: '#f6f6f6', 
              borderRadius: '6px',
              border: '1px solid #d9d9d9',
              marginBottom: '16px'
            }}>
              <Text code style={{ fontSize: '16px', wordBreak: 'break-all' }}>
                {newTokenVisible.token}
              </Text>
            </div>

            <Button
              type="primary"
              icon={<CopyOutlined />}
              onClick={() => copyToClipboard(newTokenVisible.token)}
            >
              Copy Token
            </Button>
          </div>
        )}
      </Modal>
    </div>
  );
};