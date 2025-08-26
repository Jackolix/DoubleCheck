import React, { useState } from 'react';
import {
  Table,
  Card,
  Space,
  Button,
  Input,
  Tag,
  Typography,
  Tooltip,
  Modal,
  Form,
  Switch,
  Select,
  message,
  Dropdown,
  type MenuProps,
  Badge
} from 'antd';
import {
  SearchOutlined,
  PlusOutlined,
  EditOutlined,
  DeleteOutlined,
  DesktopOutlined,
  MoreOutlined,
  ExclamationCircleOutlined,
  WifiOutlined,
  DisconnectOutlined,
  SettingOutlined
} from '@ant-design/icons';
import { useQuery, useMutation, useQueryClient } from '@tanstack/react-query';
import { format, formatDistance } from 'date-fns';
import { useNavigate } from 'react-router-dom';
import type { Machine } from '../../types/api';
import apiService from '../../services/api';
import { MachineRegistrationModal } from '../../components/MachineRegistrationModal';

const { Search } = Input;
const { Text } = Typography;
const { Option } = Select;


export const MachinesList: React.FC = () => {
  const navigate = useNavigate();
  const [page, setPage] = useState(1);
  const [pageSize, setPageSize] = useState(20);
  const [searchTerm, setSearchTerm] = useState('');
  const [editingMachine, setEditingMachine] = useState<Machine | null>(null);
  const [isModalVisible, setIsModalVisible] = useState(false);
  const [isRegistrationModalVisible, setIsRegistrationModalVisible] = useState(false);
  const [form] = Form.useForm();
  const queryClient = useQueryClient();

  const { data, isLoading } = useQuery({
    queryKey: ['machines', page, pageSize, searchTerm],
    queryFn: () => apiService.getMachines(page, pageSize),
    placeholderData: (previousData) => previousData,
  });

  const updateMachineMutation = useMutation({
    mutationFn: ({ id, updates }: { id: string; updates: Partial<Machine> }) =>
      apiService.updateMachine(id, updates),
    onSuccess: () => {
      queryClient.invalidateQueries({ queryKey: ['machines'] });
      message.success('Machine updated successfully');
      setIsModalVisible(false);
      setEditingMachine(null);
    },
    onError: () => {
      message.error('Failed to update machine');
    },
  });

  const deleteMachineMutation = useMutation({
    mutationFn: (id: string) => apiService.deleteMachine(id),
    onSuccess: () => {
      queryClient.invalidateQueries({ queryKey: ['machines'] });
      message.success('Machine deleted successfully');
    },
    onError: () => {
      message.error('Failed to delete machine');
    },
  });

  const handleEdit = (machine: Machine) => {
    setEditingMachine(machine);
    form.setFieldsValue({
      hostname: machine.hostname,
      ip_address: machine.ip_address || '',
      os_version: machine.os_version || '',
      is_enabled: machine.is_enabled,
    });
    setIsModalVisible(true);
  };

  const handleDelete = (machine: Machine) => {
    Modal.confirm({
      title: 'Delete Machine',
      icon: <ExclamationCircleOutlined />,
      content: `Are you sure you want to delete machine "${machine.hostname}"?`,
      okText: 'Yes, Delete',
      okType: 'danger',
      cancelText: 'Cancel',
      onOk: () => deleteMachineMutation.mutate(machine.id),
    });
  };

  const handleToggleStatus = (machine: Machine) => {
    updateMachineMutation.mutate({
      id: machine.id,
      updates: { is_enabled: !machine.is_enabled }
    });
  };

  const handleModalSubmit = async () => {
    try {
      const values = await form.validateFields();
      if (editingMachine) {
        updateMachineMutation.mutate({
          id: editingMachine.id,
          updates: values
        });
      }
    } catch (error) {
      console.error('Validation failed:', error);
    }
  };

  const getStatusInfo = (machine: Machine) => {
    const now = new Date();
    const lastSeen = machine.last_seen ? new Date(machine.last_seen) : null;
    
    if (!machine.is_enabled) {
      return { status: 'disabled', color: 'default', text: 'Disabled' };
    }
    
    if (!lastSeen) {
      return { status: 'never', color: 'default', text: 'Never seen' };
    }

    const minutesAgo = (now.getTime() - lastSeen.getTime()) / (1000 * 60);
    
    if (minutesAgo < 30) {
      return { status: 'online', color: 'success', text: 'Online' };
    } else if (minutesAgo < 60) {
      return { status: 'recent', color: 'processing', text: 'Recent' };
    } else {
      return { status: 'offline', color: 'error', text: 'Offline' };
    }
  };

  const getRegistrationMethodColor = (method: string) => {
    switch (method) {
      case 'automatic': return 'green';
      case 'deploy_token': return 'blue';
      case 'manual_token': return 'orange';
      default: return 'default';
    }
  };

  const getActionMenuItems = (machine: Machine): MenuProps['items'] => [
    {
      key: 'edit',
      icon: <EditOutlined />,
      label: 'Edit Machine',
      onClick: () => handleEdit(machine),
    },
    {
      key: 'toggle',
      icon: machine.is_enabled ? <DisconnectOutlined /> : <WifiOutlined />,
      label: machine.is_enabled ? 'Disable Machine' : 'Enable Machine',
      onClick: () => handleToggleStatus(machine),
    },
    {
      key: 'settings',
      icon: <SettingOutlined />,
      label: 'Machine Details',
      onClick: () => {
        navigate(`/machines/${machine.id}`);
      },
    },
    {
      type: 'divider',
    },
    {
      key: 'delete',
      icon: <DeleteOutlined />,
      label: 'Delete Machine',
      danger: true,
      onClick: () => handleDelete(machine),
    },
  ];

  const columns = [
    {
      title: 'Machine',
      key: 'machine',
      render: (_: any, record: Machine) => (
        <Space>
          <div style={{ position: 'relative' }}>
            <DesktopOutlined 
              style={{ 
                fontSize: 24,
                color: record.is_enabled ? '#1890ff' : '#d9d9d9' 
              }}
            />
            <Badge
              dot
              status={getStatusInfo(record).status as any}
              style={{ position: 'absolute', top: -2, right: -2 }}
            />
          </div>
          <div>
            <Button 
              type="link" 
              style={{ padding: 0, fontSize: '14px', fontWeight: 'bold' }}
              onClick={() => navigate(`/machines/${record.id}`)}
            >
              {record.hostname}
            </Button>
            <br />
            <Text type="secondary" style={{ fontSize: 11 }}>
              {record.machine_guid.substring(0, 8)}...
            </Text>
          </div>
        </Space>
      ),
    },
    {
      title: 'Status',
      key: 'status',
      render: (_: any, record: Machine) => {
        const statusInfo = getStatusInfo(record);
        return (
          <Space direction="vertical" size={0}>
            <Tag color={statusInfo.color}>
              {statusInfo.text}
            </Tag>
            {record.last_seen && (
              <Text type="secondary" style={{ fontSize: 11 }}>
                {formatDistance(new Date(record.last_seen), new Date(), { addSuffix: true })}
              </Text>
            )}
          </Space>
        );
      },
    },
    {
      title: 'Network',
      key: 'network',
      render: (_: any, record: Machine) => (
        <Space direction="vertical" size={0}>
          <Text style={{ fontSize: 12 }}>
            {record.ip_address || 'N/A'}
          </Text>
          <Text type="secondary" style={{ fontSize: 11 }}>
            {record.os_version || 'Unknown OS'}
          </Text>
        </Space>
      ),
    },
    {
      title: 'Registration',
      key: 'registration',
      render: (_: any, record: Machine) => (
        <Space direction="vertical" size={0}>
          <Tag color={getRegistrationMethodColor(record.registration_method)}>
            {record.registration_method?.replace('_', ' ').toUpperCase() || 'UNKNOWN'}
          </Tag>
          <Text type="secondary" style={{ fontSize: 11 }}>
            v{record.credential_provider_version || '0.0.0'}
          </Text>
        </Space>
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
      render: (_: any, record: Machine) => (
        <Dropdown
          menu={{ items: getActionMenuItems(record) }}
          trigger={['click']}
        >
          <Button type="text" icon={<MoreOutlined />} />
        </Dropdown>
      ),
    },
  ];

  const filteredData = (data?.machines || []).filter(machine =>
    machine.hostname.toLowerCase().includes(searchTerm.toLowerCase()) ||
    machine.machine_guid.toLowerCase().includes(searchTerm.toLowerCase()) ||
    machine.ip_address?.toLowerCase().includes(searchTerm.toLowerCase())
  ) || [];

  return (
    <div>
      <Card>
        <div style={{ marginBottom: 16, display: 'flex', justifyContent: 'space-between', alignItems: 'center' }}>
          <Space>
            <Search
              placeholder="Search machines..."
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
            onClick={() => setIsRegistrationModalVisible(true)}
          >
            Register Machine
          </Button>
        </div>

        <Table
          columns={columns}
          dataSource={filteredData}
          rowKey="machine_guid"
          loading={isLoading}
          pagination={{
            current: page,
            pageSize: pageSize,
            total: data?.total || 0,
            showSizeChanger: true,
            showQuickJumper: true,
            showTotal: (total, range) =>
              `${range[0]}-${range[1]} of ${total} machines`,
            onChange: (newPage, newPageSize) => {
              setPage(newPage);
              setPageSize(newPageSize || 20);
            },
          }}
          scroll={{ x: 800 }}
        />
      </Card>

      <Modal
        title={editingMachine ? 'Edit Machine' : 'Add New Machine'}
        open={isModalVisible}
        onOk={handleModalSubmit}
        onCancel={() => {
          setIsModalVisible(false);
          setEditingMachine(null);
        }}
        confirmLoading={updateMachineMutation.isPending}
        width={600}
      >
        <Form
          form={form}
          layout="vertical"
          style={{ marginTop: 20 }}
        >
          <Form.Item
            label="Hostname"
            name="hostname"
            rules={[{ required: true, message: 'Hostname is required' }]}
          >
            <Input placeholder="Enter hostname" />
          </Form.Item>

          <Form.Item
            label="IP Address"
            name="ip_address"
          >
            <Input placeholder="Enter IP address (e.g., 192.168.1.100)" />
          </Form.Item>

          <Form.Item
            label="OS Version"
            name="os_version"
          >
            <Select placeholder="Select OS version">
              <Option value="Windows 10">Windows 10</Option>
              <Option value="Windows 11">Windows 11</Option>
              <Option value="Windows Server 2019">Windows Server 2019</Option>
              <Option value="Windows Server 2022">Windows Server 2022</Option>
            </Select>
          </Form.Item>

          <Form.Item
            label="Machine Enabled"
            name="is_enabled"
            valuePropName="checked"
          >
            <Switch />
          </Form.Item>
        </Form>
      </Modal>

      <MachineRegistrationModal
        visible={isRegistrationModalVisible}
        onCancel={() => setIsRegistrationModalVisible(false)}
      />
    </div>
  );
};