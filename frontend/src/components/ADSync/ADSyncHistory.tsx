import React, { useState, useEffect } from 'react';
import {
  Table,
  Card,
  Space,
  Tag,
  Button,
  Modal,
  Alert,
  Typography,
  Row,
  Col,
  Statistic,
  Progress,
  Tooltip,
  Input,
  Select,
  message,
  List
} from 'antd';
import {
  CheckCircleOutlined,
  ExclamationCircleOutlined,
  SyncOutlined,
  ClockCircleOutlined,
  InfoCircleOutlined,
  SearchOutlined,
  ReloadOutlined,
  DownloadOutlined,
  EyeOutlined
} from '@ant-design/icons';
import type { ADSyncJob } from '../../types/api';
import { getSyncHistory, getSyncJobDetails } from '../../services/api';
import type { ColumnsType } from 'antd/es/table';

const { Text } = Typography;
const { Option } = Select;

export const ADSyncHistory: React.FC = () => {
  const [jobs, setJobs] = useState<ADSyncJob[]>([]);
  const [filteredJobs, setFilteredJobs] = useState<ADSyncJob[]>([]);
  const [loading, setLoading] = useState(true);
  const [selectedJob, setSelectedJob] = useState<ADSyncJob | null>(null);
  const [detailModalVisible, setDetailModalVisible] = useState(false);
  const [searchText, setSearchText] = useState('');
  const [statusFilter, setStatusFilter] = useState<string>('all');
  const [modeFilter, setModeFilter] = useState<string>('all');

  const fetchHistory = async (limit = 50) => {
    try {
      setLoading(true);
      const result = await getSyncHistory(limit);
      setJobs(result.data);
      setFilteredJobs(result.data);
    } catch (error) {
      message.error('Failed to load sync history');
      console.error('Failed to fetch sync history:', error);
    } finally {
      setLoading(false);
    }
  };

  useEffect(() => {
    fetchHistory();
  }, []);

  useEffect(() => {
    let filtered = jobs;

    // Filter by search text
    if (searchText) {
      filtered = filtered.filter(job =>
        job.job_id.toLowerCase().includes(searchText.toLowerCase())
      );
    }

    // Filter by status
    if (statusFilter !== 'all') {
      filtered = filtered.filter(job => job.status === statusFilter);
    }

    // Filter by mode
    if (modeFilter !== 'all') {
      filtered = filtered.filter(job => job.sync_mode === modeFilter);
    }

    setFilteredJobs(filtered);
  }, [jobs, searchText, statusFilter, modeFilter]);

  const getStatusColor = (status: string) => {
    switch (status) {
      case 'completed':
        return 'success';
      case 'failed':
        return 'error';
      case 'running':
        return 'processing';
      default:
        return 'default';
    }
  };

  const getStatusIcon = (status: string) => {
    switch (status) {
      case 'completed':
        return <CheckCircleOutlined />;
      case 'failed':
        return <ExclamationCircleOutlined />;
      case 'running':
        return <SyncOutlined spin />;
      default:
        return <ClockCircleOutlined />;
    }
  };

  const formatDuration = (seconds?: number) => {
    if (!seconds) return 'N/A';
    
    const minutes = Math.floor(seconds / 60);
    const remainingSeconds = seconds % 60;
    
    if (minutes > 0) {
      return `${minutes}m ${remainingSeconds}s`;
    }
    return `${remainingSeconds}s`;
  };

  const showJobDetails = async (job: ADSyncJob) => {
    try {
      const details = await getSyncJobDetails(job.job_id);
      setSelectedJob(details.data || job);
      setDetailModalVisible(true);
    } catch (error) {
      console.error('Failed to fetch job details:', error);
      setSelectedJob(job);
      setDetailModalVisible(true);
    }
  };

  const calculateStats = () => {
    const totalJobs = filteredJobs.length;
    const completedJobs = filteredJobs.filter(job => job.status === 'completed').length;
    const failedJobs = filteredJobs.filter(job => job.status === 'failed').length;
    const runningJobs = filteredJobs.filter(job => job.status === 'running').length;
    
    const totalUsersFound = filteredJobs.reduce((sum, job) => sum + job.users_found, 0);
    const totalUsersCreated = filteredJobs.reduce((sum, job) => sum + job.users_created, 0);
    const totalUsersUpdated = filteredJobs.reduce((sum, job) => sum + job.users_updated, 0);
    
    const successRate = totalJobs > 0 ? Math.round((completedJobs / totalJobs) * 100) : 0;

    return {
      totalJobs,
      completedJobs,
      failedJobs,
      runningJobs,
      totalUsersFound,
      totalUsersCreated,
      totalUsersUpdated,
      successRate
    };
  };

  const stats = calculateStats();

  const columns: ColumnsType<ADSyncJob> = [
    {
      title: 'Job ID',
      dataIndex: 'job_id',
      key: 'job_id',
      width: 120,
      render: (text: string) => (
        <Text code style={{ fontSize: '12px' }}>
          {text.substring(0, 8)}...
        </Text>
      ),
    },
    {
      title: 'Status',
      dataIndex: 'status',
      key: 'status',
      width: 100,
      render: (status: string) => (
        <Tag color={getStatusColor(status)} icon={getStatusIcon(status)}>
          {status.toUpperCase()}
        </Tag>
      ),
    },
    {
      title: 'Mode',
      dataIndex: 'sync_mode',
      key: 'sync_mode',
      width: 80,
      render: (mode: string) => (
        <Tag color="blue">{mode?.toUpperCase()}</Tag>
      ),
    },
    {
      title: 'Started',
      dataIndex: 'started_at',
      key: 'started_at',
      width: 140,
      render: (date: string) => (
        <div>
          <div>{new Date(date).toLocaleDateString()}</div>
          <Text type="secondary" style={{ fontSize: '12px' }}>
            {new Date(date).toLocaleTimeString()}
          </Text>
        </div>
      ),
    },
    {
      title: 'Duration',
      dataIndex: 'duration_seconds',
      key: 'duration_seconds',
      width: 80,
      render: (seconds: number) => (
        <Text>{formatDuration(seconds)}</Text>
      ),
    },
    {
      title: 'Users',
      key: 'users',
      width: 120,
      render: (_, record) => (
        <div>
          <div>
            <Text type="secondary">Found:</Text> <Text strong>{record.users_found}</Text>
          </div>
          <div>
            <Text type="secondary" style={{ fontSize: '12px' }}>
              <span style={{ color: '#3f8600' }}>+{record.users_created}</span>
              {' / '}
              <span style={{ color: '#1890ff' }}>~{record.users_updated}</span>
            </Text>
          </div>
        </div>
      ),
    },
    {
      title: 'Errors',
      dataIndex: 'errors_count',
      key: 'errors_count',
      width: 80,
      render: (count: number) => (
        count > 0 ? (
          <Text style={{ color: '#cf1322' }}>{count}</Text>
        ) : (
          <Text type="secondary">0</Text>
        )
      ),
    },
    {
      title: 'Actions',
      key: 'actions',
      width: 100,
      render: (_, record) => (
        <Space size="small">
          <Tooltip title="View Details">
            <Button
              type="text"
              icon={<EyeOutlined />}
              size="small"
              onClick={() => showJobDetails(record)}
            />
          </Tooltip>
        </Space>
      ),
    },
  ];

  const renderJobDetailsModal = () => {
    if (!selectedJob) return null;

    return (
      <Modal
        title={`Sync Job Details - ${selectedJob.job_id}`}
        open={detailModalVisible}
        onCancel={() => setDetailModalVisible(false)}
        footer={[
          <Button key="close" onClick={() => setDetailModalVisible(false)}>
            Close
          </Button>
        ]}
        width={800}
      >
        <Space direction="vertical" size="large" style={{ width: '100%' }}>
          {/* Job Summary */}
          <Card size="small" title="Summary">
            <Row gutter={16}>
              <Col span={6}>
                <Statistic
                  title="Status"
                  value={selectedJob.status}
                  prefix={getStatusIcon(selectedJob.status)}
                />
              </Col>
              <Col span={6}>
                <Statistic
                  title="Duration"
                  value={formatDuration(selectedJob.duration_seconds)}
                  prefix={<ClockCircleOutlined />}
                />
              </Col>
              <Col span={6}>
                <Statistic
                  title="Users Found"
                  value={selectedJob.users_found}
                  prefix={<SearchOutlined />}
                />
              </Col>
              <Col span={6}>
                <Statistic
                  title="Errors"
                  value={selectedJob.errors_count}
                  prefix={<ExclamationCircleOutlined />}
                  valueStyle={{ color: selectedJob.errors_count > 0 ? '#cf1322' : '#3f8600' }}
                />
              </Col>
            </Row>
          </Card>

          {/* Results Breakdown */}
          <Card size="small" title="Results">
            <Row gutter={16}>
              <Col span={8}>
                <div style={{ textAlign: 'center' }}>
                  <div style={{ fontSize: '24px', fontWeight: 'bold', color: '#3f8600' }}>
                    {selectedJob.users_created}
                  </div>
                  <Text type="secondary">Users Created</Text>
                </div>
              </Col>
              <Col span={8}>
                <div style={{ textAlign: 'center' }}>
                  <div style={{ fontSize: '24px', fontWeight: 'bold', color: '#1890ff' }}>
                    {selectedJob.users_updated}
                  </div>
                  <Text type="secondary">Users Updated</Text>
                </div>
              </Col>
              <Col span={8}>
                <div style={{ textAlign: 'center' }}>
                  <div style={{ fontSize: '24px', fontWeight: 'bold', color: '#8c8c8c' }}>
                    {selectedJob.users_found - selectedJob.users_created - selectedJob.users_updated}
                  </div>
                  <Text type="secondary">No Changes</Text>
                </div>
              </Col>
            </Row>
          </Card>

          {/* Error Details */}
          {selectedJob.error_details && selectedJob.error_details.length > 0 && (
            <Card size="small" title={`Errors (${selectedJob.error_details.length})`}>
              <Alert
                type="error"
                message="Sync encountered errors"
                style={{ marginBottom: 16 }}
              />
              <List
                size="small"
                dataSource={selectedJob.error_details}
                renderItem={(error, index) => (
                  <List.Item>
                    <Text code>{index + 1}.</Text> {error}
                  </List.Item>
                )}
                style={{ maxHeight: 200, overflowY: 'auto' }}
              />
            </Card>
          )}

          {/* Timing Information */}
          <Card size="small" title="Timing">
            <Row gutter={16}>
              <Col span={12}>
                <Text strong>Started:</Text>
                <br />
                <Text>{new Date(selectedJob.started_at).toLocaleString()}</Text>
              </Col>
              <Col span={12}>
                <Text strong>Completed:</Text>
                <br />
                <Text>
                  {selectedJob.completed_at
                    ? new Date(selectedJob.completed_at).toLocaleString()
                    : 'In Progress'
                  }
                </Text>
              </Col>
            </Row>
          </Card>
        </Space>
      </Modal>
    );
  };

  return (
    <div>
      {/* Statistics Cards */}
      <Row gutter={16} style={{ marginBottom: 24 }}>
        <Col span={6}>
          <Card>
            <Statistic
              title="Total Jobs"
              value={stats.totalJobs}
              prefix={<SyncOutlined />}
            />
          </Card>
        </Col>
        <Col span={6}>
          <Card>
            <Statistic
              title="Success Rate"
              value={stats.successRate}
              suffix="%"
              prefix={<CheckCircleOutlined />}
              valueStyle={{ 
                color: stats.successRate >= 90 ? '#3f8600' : 
                       stats.successRate >= 70 ? '#fa8c16' : '#cf1322' 
              }}
            />
            <Progress
              percent={stats.successRate}
              size="small"
              showInfo={false}
              strokeColor={
                stats.successRate >= 90 ? '#3f8600' : 
                stats.successRate >= 70 ? '#fa8c16' : '#cf1322'
              }
            />
          </Card>
        </Col>
        <Col span={6}>
          <Card>
            <Statistic
              title="Users Created"
              value={stats.totalUsersCreated}
              prefix={<InfoCircleOutlined />}
              valueStyle={{ color: '#3f8600' }}
            />
          </Card>
        </Col>
        <Col span={6}>
          <Card>
            <Statistic
              title="Users Updated"
              value={stats.totalUsersUpdated}
              prefix={<ReloadOutlined />}
              valueStyle={{ color: '#1890ff' }}
            />
          </Card>
        </Col>
      </Row>

      {/* Filters */}
      <Card style={{ marginBottom: 16 }}>
        <Row gutter={16}>
          <Col span={6}>
            <Input
              placeholder="Search by job ID"
              prefix={<SearchOutlined />}
              value={searchText}
              onChange={(e) => setSearchText(e.target.value)}
              allowClear
            />
          </Col>
          <Col span={4}>
            <Select
              placeholder="Filter by status"
              style={{ width: '100%' }}
              value={statusFilter}
              onChange={setStatusFilter}
            >
              <Option value="all">All Status</Option>
              <Option value="completed">Completed</Option>
              <Option value="failed">Failed</Option>
              <Option value="running">Running</Option>
            </Select>
          </Col>
          <Col span={4}>
            <Select
              placeholder="Filter by mode"
              style={{ width: '100%' }}
              value={modeFilter}
              onChange={setModeFilter}
            >
              <Option value="all">All Modes</Option>
              <Option value="ldap">LDAP</Option>
              <Option value="entra">Entra ID</Option>
            </Select>
          </Col>
          <Col span={6}>
            <Space>
              <Button
                icon={<ReloadOutlined />}
                onClick={() => fetchHistory()}
                loading={loading}
              >
                Refresh
              </Button>
              <Button
                icon={<DownloadOutlined />}
                onClick={() => message.info('Export functionality coming soon')}
              >
                Export
              </Button>
            </Space>
          </Col>
        </Row>
      </Card>

      {/* Jobs Table */}
      <Card title={`Sync History (${filteredJobs.length} jobs)`}>
        <Table
          columns={columns}
          dataSource={filteredJobs}
          rowKey="job_id"
          loading={loading}
          pagination={{
            total: filteredJobs.length,
            pageSize: 20,
            showSizeChanger: true,
            showQuickJumper: true,
            showTotal: (total, range) =>
              `${range[0]}-${range[1]} of ${total} jobs`,
          }}
          size="small"
        />
      </Card>

      {renderJobDetailsModal()}
    </div>
  );
};

export default ADSyncHistory;