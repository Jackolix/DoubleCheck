import React, { useState } from 'react';
import {
  Table,
  Card,
  Space,
  Button,
  Input,
  Tag,
  Avatar,
  Typography,
  Tooltip,
  Modal,
  Form,
  Switch,
  message,
  Dropdown,
  type MenuProps
} from 'antd';
import {
  SearchOutlined,
  PlusOutlined,
  EditOutlined,
  DeleteOutlined,
  LockOutlined,
  UnlockOutlined,
  UserOutlined,
  MoreOutlined,
  ExclamationCircleOutlined,
  SecurityScanOutlined
} from '@ant-design/icons';
import { useQuery, useMutation, useQueryClient } from '@tanstack/react-query';
import { format } from 'date-fns';
import { useNavigate } from 'react-router-dom';
import type { User } from '../../types/api';
import apiService from '../../services/api';

const { Search } = Input;
const { Text } = Typography;


export const UsersList: React.FC = () => {
  const navigate = useNavigate();
  const [page, setPage] = useState(1);
  const [pageSize, setPageSize] = useState(20);
  const [searchTerm, setSearchTerm] = useState('');
  const [editingUser, setEditingUser] = useState<User | null>(null);
  const [isModalVisible, setIsModalVisible] = useState(false);
  const [form] = Form.useForm();
  const queryClient = useQueryClient();

  const { data, isLoading } = useQuery({
    queryKey: ['users', page, pageSize, searchTerm],
    queryFn: () => apiService.getUsers(page, pageSize),
    placeholderData: (previousData) => previousData,
  });

  const createUserMutation = useMutation({
    mutationFn: (userData: any) => apiService.createUser(userData),
    onSuccess: () => {
      queryClient.invalidateQueries({ queryKey: ['users'] });
      message.success('User created successfully');
      setIsModalVisible(false);
      setEditingUser(null);
      form.resetFields();
    },
    onError: () => {
      message.error('Failed to create user');
    },
  });

  const updateUserMutation = useMutation({
    mutationFn: ({ id, updates }: { id: string; updates: Partial<User> }) =>
      apiService.updateUser(id, updates),
    onSuccess: () => {
      queryClient.invalidateQueries({ queryKey: ['users'] });
      message.success('User updated successfully');
      setIsModalVisible(false);
      setEditingUser(null);
    },
    onError: () => {
      message.error('Failed to update user');
    },
  });

  const deleteUserMutation = useMutation({
    mutationFn: (id: string) => apiService.deleteUser(id),
    onSuccess: () => {
      queryClient.invalidateQueries({ queryKey: ['users'] });
      message.success('User deleted successfully');
    },
    onError: () => {
      message.error('Failed to delete user');
    },
  });

  const handleEdit = (user: User) => {
    setEditingUser(user);
    form.setFieldsValue({
      username: user.username,
      domain: user.domain,
      display_name: user.display_name || '',
      is_enabled: user.is_enabled,
      require_2fa: user.require_2fa,
    });
    setIsModalVisible(true);
  };

  const handleDelete = (user: User) => {
    Modal.confirm({
      title: 'Delete User',
      icon: <ExclamationCircleOutlined />,
      content: `Are you sure you want to delete user "${user.domain ? `${user.username}@${user.domain}` : user.username}"?`,
      okText: 'Yes, Delete',
      okType: 'danger',
      cancelText: 'Cancel',
      onOk: () => deleteUserMutation.mutate(user.id),
    });
  };

  const handleToggleStatus = (user: User) => {
    updateUserMutation.mutate({
      id: user.id,
      updates: { is_enabled: !user.is_enabled }
    });
  };

  const handleModalSubmit = async () => {
    try {
      const values = await form.validateFields();
      if (editingUser) {
        updateUserMutation.mutate({
          id: editingUser.id,
          updates: values
        });
      } else {
        // Creating new user
        createUserMutation.mutate(values);
      }
    } catch (error) {
      console.error('Validation failed:', error);
    }
  };

  const getActionMenuItems = (user: User): MenuProps['items'] => [
    {
      key: 'edit',
      icon: <EditOutlined />,
      label: 'Edit User',
      onClick: () => handleEdit(user),
    },
    {
      key: '2fa',
      icon: <SecurityScanOutlined />,
      label: 'Manage 2FA',
      onClick: () => navigate(`/users/${user.id}`),
    },
    {
      key: 'toggle',
      icon: user.is_enabled ? <LockOutlined /> : <UnlockOutlined />,
      label: user.is_enabled ? 'Disable User' : 'Enable User',
      onClick: () => handleToggleStatus(user),
    },
    {
      type: 'divider',
    },
    {
      key: 'delete',
      icon: <DeleteOutlined />,
      label: 'Delete User',
      danger: true,
      onClick: () => handleDelete(user),
    },
  ];

  const columns = [
    {
      title: 'User',
      key: 'user',
      render: (_: any, record: User) => (
        <Space>
          <Avatar 
            size="small" 
            icon={<UserOutlined />}
            style={{ 
              backgroundColor: record.is_enabled ? '#1890ff' : '#d9d9d9' 
            }}
          />
          <div>
            <Text strong>{record.display_name || record.username}</Text>
            <br />
            <Text type="secondary" style={{ fontSize: 12 }}>
              {record.domain ? `${record.username}@${record.domain}` : record.username}
            </Text>
          </div>
        </Space>
      ),
    },
    {
      title: 'Status',
      key: 'status',
      render: (_: any, record: User) => (
        <Space direction="vertical" size={0}>
          <Tag color={record.is_enabled ? 'success' : 'default'}>
            {record.is_enabled ? 'Active' : 'Disabled'}
          </Tag>
          {record.locked_until && new Date(record.locked_until) > new Date() && (
            <Tag color="error" icon={<LockOutlined />}>
              Locked
            </Tag>
          )}
        </Space>
      ),
    },
    {
      title: '2FA Required',
      dataIndex: 'require_2fa',
      key: 'require_2fa',
      render: (require2fa: boolean) => (
        <Tag color={require2fa ? 'success' : 'warning'}>
          {require2fa ? 'Required' : 'Optional'}
        </Tag>
      ),
    },
    {
      title: 'Created',
      dataIndex: 'created_at',
      key: 'created_at',
      render: (date: string) => (
        <Tooltip title={format(new Date(date), 'PPpp')}>
          <Text type="secondary" style={{ fontSize: 12 }}>
            {format(new Date(date), 'MMM dd, yyyy')}
          </Text>
        </Tooltip>
      ),
    },
    {
      title: 'Actions',
      key: 'actions',
      width: 80,
      render: (_: any, record: User) => (
        <Dropdown
          menu={{ items: getActionMenuItems(record) }}
          trigger={['click']}
        >
          <Button type="text" icon={<MoreOutlined />} />
        </Dropdown>
      ),
    },
  ];

  const filteredData = (data?.users || []).filter(user =>
    user.username.toLowerCase().includes(searchTerm.toLowerCase()) ||
    (user.domain && user.domain.toLowerCase().includes(searchTerm.toLowerCase())) ||
    user.display_name?.toLowerCase().includes(searchTerm.toLowerCase())
  ) || [];

  return (
    <div>
      <Card>
        <div style={{ marginBottom: 16, display: 'flex', justifyContent: 'space-between', alignItems: 'center' }}>
          <Space>
            <Search
              placeholder="Search users..."
              allowClear
              style={{ width: 300 }}
              value={searchTerm}
              onChange={(e) => setSearchTerm(e.target.value)}
              prefix={<SearchOutlined />}
            />
          </Space>
          <Button
            type="primary"
            icon={<PlusOutlined />}
            onClick={() => {
              setEditingUser(null);
              form.resetFields();
              setIsModalVisible(true);
            }}
          >
            Add User
          </Button>
        </div>

        <Table
          columns={columns}
          dataSource={filteredData}
          rowKey="id"
          loading={isLoading}
          pagination={{
            current: page,
            pageSize: pageSize,
            total: data?.total || 0,
            showSizeChanger: true,
            showQuickJumper: true,
            showTotal: (total, range) =>
              `${range[0]}-${range[1]} of ${total} users`,
            onChange: (newPage, newPageSize) => {
              setPage(newPage);
              setPageSize(newPageSize || 20);
            },
          }}
          scroll={{ x: 800 }}
        />
      </Card>

      <Modal
        title={editingUser ? 'Edit User' : 'Add New User'}
        open={isModalVisible}
        onOk={handleModalSubmit}
        onCancel={() => {
          setIsModalVisible(false);
          setEditingUser(null);
        }}
        confirmLoading={editingUser ? updateUserMutation.isPending : createUserMutation.isPending}
        width={600}
      >
        <Form
          form={form}
          layout="vertical"
          style={{ marginTop: 20 }}
        >
          <Form.Item
            label="Username"
            name="username"
            rules={[{ required: true, message: 'Username is required' }]}
          >
            <Input placeholder="Enter username" />
          </Form.Item>

          <Form.Item
            label="Domain (Optional)"
            name="domain"
            rules={[]}
          >
            <Input placeholder="Leave empty for no domain / workgroup" />
          </Form.Item>

          <Form.Item
            label="Display Name"
            name="display_name"
          >
            <Input placeholder="Enter display name" />
          </Form.Item>

          <Space size="large" style={{ width: '100%' }}>
            <Form.Item
              label="User Enabled"
              name="is_enabled"
              valuePropName="checked"
            >
              <Switch />
            </Form.Item>

            <Form.Item
              label="Require 2FA"
              name="require_2fa"
              valuePropName="checked"
            >
              <Switch />
            </Form.Item>
          </Space>

        </Form>
      </Modal>
    </div>
  );
};