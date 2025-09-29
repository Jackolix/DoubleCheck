import React, { useState, useEffect } from 'react';
import {
  Card,
  Row,
  Col,
  Statistic,
  Button,
  Space,
  Tag,
  Alert,
  Typography,
  Spin,
  Tooltip,
  Modal,
  message
} from 'antd';
import {
  SyncOutlined,
  CheckCircleOutlined,
  ExclamationCircleOutlined,
  ClockCircleOutlined,
  SettingOutlined,
  PlayCircleOutlined,
  ReloadOutlined,
  InfoCircleOutlined
} from '@ant-design/icons';
import type { ADSyncConfig, ADSyncStats, ADSyncJob } from '../../types/api';
import {
  getADSyncConfig,
  getADSyncStats,
  getSyncHistory,
  startADSync
} from '../../services/api';
import { ADSyncWizard } from './ADSyncWizard';

const { Title, Text } = Typography;

export const ADSyncDashboard: React.FC = () => {
  const [config, setConfig] = useState<ADSyncConfig | null>(null);
  const [stats, setStats] = useState<ADSyncStats | null>(null);
  const [recentJobs, setRecentJobs] = useState<ADSyncJob[]>([]);
  const [loading, setLoading] = useState(true);
  const [syncLoading, setSyncLoading] = useState(false);
  const [showWizard, setShowWizard] = useState(false);

  const fetchData = async () => {
    try {
      setLoading(true);
      const [configResult, statsResult, jobsResult] = await Promise.all([
        getADSyncConfig(),
        getADSyncStats(),
        getSyncHistory(5) // Get last 5 jobs
      ]);

      setConfig(configResult.data);
      setStats(statsResult.data);
      setRecentJobs(jobsResult.data);
    } catch (error) {
      message.error('Failed to load AD sync data');
      console.error('Failed to fetch AD sync data:', error);
    } finally {
      setLoading(false);
    }
  };

  useEffect(() => {
    fetchData();
    
    // Set up polling for real-time updates, but pause when wizard is open
    const interval = setInterval(() => {
      if (!showWizard) {
        fetchData();
      }
    }, 30000); // Poll every 30 seconds
    return () => clearInterval(interval);
  }, [showWizard]);

  const handleStartSync = async () => {
    try {
      setSyncLoading(true);
      const result = await startADSync();
      
      if (result.success) {
        message.success('AD sync started successfully');
        // Refresh data after a short delay
        setTimeout(fetchData, 2000);
      } else {
        message.error('Failed to start AD sync');
      }
    } catch (error) {
      message.error('Failed to start AD sync');
      console.error('Sync start error:', error);
    } finally {
      setSyncLoading(false);
    }
  };

  const handleConfigComplete = (newConfig: ADSyncConfig) => {
    setConfig(newConfig);
    setShowWizard(false);
    fetchData(); // Refresh data
    message.success('AD sync configuration updated successfully');
  };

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

  const renderConfigStatus = () => {
    if (!config) return null;

    return (
      <Card>
        <div style={{ display: 'flex', justifyContent: 'space-between', alignItems: 'start' }}>
          <div>
            <Title level={4}>Configuration Status</Title>
            <Space direction="vertical" size="small">
              <div>
                <Text strong>Status: </Text>
                <Tag color={config.enabled ? 'green' : 'orange'} icon={getStatusIcon(config.enabled ? 'completed' : 'failed')}>
                  {config.enabled ? 'Enabled' : 'Disabled'}
                </Tag>
              </div>
              <div>
                <Text strong>Mode: </Text>
                <Tag color="blue">{config.sync_mode?.toUpperCase()}</Tag>
              </div>
              <div>
                <Text strong>Schedule: </Text>
                <Text code>{config.schedule || 'Manual only'}</Text>
              </div>
              {config.sync_mode === 'ldap' && config.ldap_server && (
                <div>
                  <Text strong>Server: </Text>
                  <Text>{config.ldap_server}:{config.ldap_port}</Text>
                </div>
              )}
              {config.sync_mode === 'entra' && config.entra_tenant_id && (
                <div>
                  <Text strong>Tenant: </Text>
                  <Text>{config.entra_tenant_id.substring(0, 8)}...</Text>
                </div>
              )}
            </Space>
          </div>
          <Space>
            <Button
              icon={<SettingOutlined />}
              onClick={() => setShowWizard(true)}
            >
              Configure
            </Button>
            <Button
              type="primary"
              icon={<PlayCircleOutlined />}
              onClick={handleStartSync}
              loading={syncLoading}
              disabled={!config.enabled}
            >
              Run Sync
            </Button>
          </Space>
        </div>
      </Card>
    );
  };

  const renderStats = () => {
    if (!stats) return null;

    const successRate = stats.total_jobs > 0 
      ? Math.round((stats.successful_jobs / stats.total_jobs) * 100)
      : 0;

    return (
      <Row gutter={16}>
        <Col span={6}>
          <Card>
            <Statistic
              title="Total Jobs (30 days)"
              value={stats.total_jobs}
              prefix={<SyncOutlined />}
            />
          </Card>
        </Col>
        <Col span={6}>
          <Card>
            <Statistic
              title="Success Rate"
              value={successRate}
              suffix="%"
              prefix={<CheckCircleOutlined />}
              valueStyle={{ color: successRate >= 90 ? '#3f8600' : successRate >= 70 ? '#fa8c16' : '#cf1322' }}
            />
          </Card>
        </Col>
        <Col span={6}>
          <Card>
            <Statistic
              title="Users Created"
              value={stats.total_created}
              prefix={<InfoCircleOutlined />}
              valueStyle={{ color: '#3f8600' }}
            />
          </Card>
        </Col>
        <Col span={6}>
          <Card>
            <Statistic
              title="Users Updated"
              value={stats.total_updated}
              prefix={<ReloadOutlined />}
              valueStyle={{ color: '#1890ff' }}
            />
          </Card>
        </Col>
      </Row>
    );
  };

  const renderRecentJobs = () => {
    if (!recentJobs || !recentJobs.length) {
      return (
        <Card title="Recent Sync Jobs">
          <div style={{ textAlign: 'center', padding: 32 }}>
            <Text type="secondary">No sync jobs found</Text>
          </div>
        </Card>
      );
    }

    return (
      <Card title="Recent Sync Jobs">
        <Space direction="vertical" style={{ width: '100%' }}>
          {recentJobs.map((job) => (
            <Card key={job.job_id} size="small" style={{ marginBottom: 8 }}>
              <Row align="middle">
                <Col span={4}>
                  <Tag color={getStatusColor(job.status)} icon={getStatusIcon(job.status)}>
                    {job.status.toUpperCase()}
                  </Tag>
                </Col>
                <Col span={3}>
                  <Tag color="blue">{job.sync_mode?.toUpperCase()}</Tag>
                </Col>
                <Col span={4}>
                  <Text strong>{new Date(job.started_at).toLocaleDateString()}</Text>
                  <br />
                  <Text type="secondary" style={{ fontSize: 12 }}>
                    {new Date(job.started_at).toLocaleTimeString()}
                  </Text>
                </Col>
                <Col span={3}>
                  <Tooltip title="Duration">
                    <Text>{formatDuration(job.duration_seconds)}</Text>
                  </Tooltip>
                </Col>
                <Col span={10}>
                  <Space size="large">
                    <div>
                      <Text type="secondary">Found:</Text> <Text strong>{job.users_found}</Text>
                    </div>
                    <div>
                      <Text type="secondary">Created:</Text> <Text strong style={{ color: '#3f8600' }}>{job.users_created}</Text>
                    </div>
                    <div>
                      <Text type="secondary">Updated:</Text> <Text strong style={{ color: '#1890ff' }}>{job.users_updated}</Text>
                    </div>
                    {job.errors_count > 0 && (
                      <div>
                        <Text type="secondary">Errors:</Text> <Text strong style={{ color: '#cf1322' }}>{job.errors_count}</Text>
                      </div>
                    )}
                  </Space>
                </Col>
              </Row>
              
              {job.errors_count > 0 && job.error_details && job.error_details.length > 0 && (
                <Alert
                  type="error"
                  message="Errors encountered during sync"
                  description={
                    <ul style={{ marginBottom: 0 }}>
                      {job.error_details.slice(0, 3).map((error, idx) => (
                        <li key={idx}>{error}</li>
                      ))}
                      {job.error_details.length > 3 && (
                        <li>... and {job.error_details.length - 3} more errors</li>
                      )}
                    </ul>
                  }
                  style={{ marginTop: 8 }}
                  showIcon
                />
              )}
            </Card>
          ))}
        </Space>
      </Card>
    );
  };

  const renderQuickStart = () => (
    <Card>
      <div style={{ textAlign: 'center', padding: 32 }}>
        <Title level={3}>Active Directory Sync</Title>
        <Text type="secondary" style={{ fontSize: 16 }}>
          Automatically synchronize users from your Active Directory
        </Text>
        <div style={{ marginTop: 24 }}>
          <Button
            type="primary"
            size="large"
            icon={<SettingOutlined />}
            onClick={() => setShowWizard(true)}
          >
            Configure AD Sync
          </Button>
        </div>
      </div>
    </Card>
  );

  if (loading) {
    return (
      <div style={{ textAlign: 'center', padding: 48 }}>
        <Spin size="large" />
      </div>
    );
  }

  if (!config || !config.sync_mode) {
    return (
      <>
        {renderQuickStart()}
        <Modal
          title="Configure AD Sync"
          open={showWizard}
          onCancel={() => setShowWizard(false)}
          footer={null}
          width={1000}
          destroyOnClose
        >
          <ADSyncWizard
            onComplete={handleConfigComplete}
            onCancel={() => setShowWizard(false)}
          />
        </Modal>
      </>
    );
  }

  return (
    <Space direction="vertical" size="large" style={{ width: '100%' }}>
      {!config.enabled && (
        <Alert
          type="warning"
          message="AD Sync is configured but disabled"
          description="Enable AD sync in the configuration to start automatic user synchronization."
          showIcon
          action={
            <Button size="small" onClick={() => setShowWizard(true)}>
              Configure
            </Button>
          }
        />
      )}

      {renderConfigStatus()}
      {renderStats()}
      {renderRecentJobs()}

      <Modal
        title="Configure AD Sync"
        open={showWizard}
        onCancel={() => setShowWizard(false)}
        footer={null}
        width={1000}
        destroyOnClose
      >
        <ADSyncWizard
          initialConfig={config}
          onComplete={handleConfigComplete}
          onCancel={() => setShowWizard(false)}
        />
      </Modal>
    </Space>
  );
};

export default ADSyncDashboard;