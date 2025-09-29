import React, { useState, useEffect } from 'react';
import {
  Card,
  Select,
  Button,
  Space,
  Alert,
  Typography,
  Tag,
  Empty,
  message,
  Tooltip
} from 'antd';
import {
  TeamOutlined,
  ReloadOutlined,
  InfoCircleOutlined,
  CheckCircleOutlined,
  ExclamationCircleOutlined
} from '@ant-design/icons';
import type { ADSyncConfig, EntraGroup } from '../../types/api';
import { listEntraGroups } from '../../services/api';

const { Option } = Select;
const { Text } = Typography;

interface EntraGroupSelectorProps {
  config: ADSyncConfig;
  selectedGroupId?: string;
  selectedGroupName?: string;
  onGroupSelect: (groupId?: string, groupName?: string) => void;
  disabled?: boolean;
}

export const EntraGroupSelector: React.FC<EntraGroupSelectorProps> = ({
  config,
  selectedGroupId,
  selectedGroupName,
  onGroupSelect,
  disabled = false
}) => {
  const [groups, setGroups] = useState<EntraGroup[]>([]);
  const [loading, setLoading] = useState(false);
  const [error, setError] = useState<string | null>(null);

  const canLoadGroups = () => {
    return config.sync_mode === 'entra' && 
           config.entra_tenant_id && 
           config.entra_client_id && 
           config.entra_client_secret;
  };

  const loadGroups = async () => {
    if (!canLoadGroups()) {
      setError('Please configure Entra ID credentials first');
      return;
    }

    setLoading(true);
    setError(null);
    
    try {
      const response = await listEntraGroups(config);
      if (response.success) {
        setGroups(response.groups);
        message.success(`Found ${response.groups.length} groups`);
      } else {
        setError('Failed to load groups');
      }
    } catch (err) {
      const errorMessage = err instanceof Error ? err.message : 'Failed to load groups';
      setError(errorMessage);
      message.error('Failed to load Entra ID groups');
    } finally {
      setLoading(false);
    }
  };

  const handleGroupChange = (value?: string) => {
    if (value) {
      const selectedGroup = groups.find(g => g.id === value);
      onGroupSelect(value, selectedGroup?.displayName);
    } else {
      onGroupSelect(undefined, undefined);
    }
  };

  const getGroupTypeLabel = (group: EntraGroup) => {
    const types = [];
    if (group.securityEnabled) types.push('Security');
    if (group.mailEnabled) types.push('Mail');
    if (group.groupTypes.includes('Unified')) types.push('Microsoft 365');
    return types.join(', ') || 'Distribution';
  };

  const renderGroupOption = (group: EntraGroup) => (
    <Option key={group.id} value={group.id}>
      <div>
        <div style={{ display: 'flex', justifyContent: 'space-between', alignItems: 'center' }}>
          <Text strong>{group.displayName}</Text>
          <Tag color={group.securityEnabled ? 'blue' : 'green'}>
            {getGroupTypeLabel(group)}
          </Tag>
        </div>
        {group.description && (
          <Text type="secondary" style={{ fontSize: '12px' }}>
            {group.description}
          </Text>
        )}
      </div>
    </Option>
  );

  useEffect(() => {
    // Auto-load groups when credentials are available
    if (canLoadGroups() && groups.length === 0) {
      loadGroups();
    }
  }, [config.entra_tenant_id, config.entra_client_id, config.entra_client_secret]);

  const renderHeader = () => (
    <div style={{ marginBottom: 16 }}>
      <Space align="center">
        <TeamOutlined style={{ fontSize: 16, color: '#1890ff' }} />
        <Text strong>Group-based Sync (Optional)</Text>
        <Tooltip title="Sync only users from a specific Entra ID group instead of all users">
          <InfoCircleOutlined style={{ color: '#8c8c8c' }} />
        </Tooltip>
      </Space>
    </div>
  );

  if (config.sync_mode !== 'entra') {
    return (
      <Card>
        {renderHeader()}
        <Alert
          type="info"
          message="Group-based sync is only available for Entra ID mode"
          description="Switch to Entra ID sync mode to filter users by group membership."
          showIcon
        />
      </Card>
    );
  }

  return (
    <Card>
      {renderHeader()}
      
      <Space direction="vertical" size="middle" style={{ width: '100%' }}>
        <Alert
          type="info"
          message="Optional: Sync users from specific group"
          description="Leave empty to sync all users. Select a group to sync only its members."
          showIcon
          style={{ marginBottom: 16 }}
        />

        {!canLoadGroups() && (
          <Alert
            type="warning"
            message="Entra ID credentials required"
            description="Please configure your Entra ID tenant ID, client ID, and client secret before loading groups."
            showIcon
          />
        )}

        <div>
          <Space>
            <Select
              style={{ width: 400 }}
              placeholder="Select a group (optional)"
              allowClear
              value={selectedGroupId}
              onChange={handleGroupChange}
              disabled={disabled || loading || !canLoadGroups()}
              loading={loading}
              showSearch
              optionFilterProp="children"
              filterOption={(input, option) => {
                const group = groups.find(g => g.id === option?.value);
                return group?.displayName.toLowerCase().includes(input.toLowerCase()) || false;
              }}
              dropdownRender={menu => (
                <div>
                  {groups.length === 0 && !loading && !error && (
                    <Empty 
                      image={Empty.PRESENTED_IMAGE_SIMPLE}
                      description="No groups loaded"
                    />
                  )}
                  {menu}
                </div>
              )}
            >
              {groups.map(renderGroupOption)}
            </Select>

            <Button
              icon={<ReloadOutlined />}
              onClick={loadGroups}
              loading={loading}
              disabled={disabled || !canLoadGroups()}
            >
              Load Groups
            </Button>
          </Space>
        </div>

        {error && (
          <Alert
            type="error"
            message="Failed to load groups"
            description={error}
            showIcon
            icon={<ExclamationCircleOutlined />}
            action={
              <Button size="small" type="text" onClick={() => setError(null)}>
                Dismiss
              </Button>
            }
          />
        )}

        {selectedGroupId && selectedGroupName && (
          <Alert
            type="success"
            message="Group selected"
            description={
              <div>
                <Text>Selected group: <Text strong>{selectedGroupName}</Text></Text>
                <br />
                <Text type="secondary">Only users who are members of this group will be synced.</Text>
              </div>
            }
            showIcon
            icon={<CheckCircleOutlined />}
          />
        )}

        {groups.length > 0 && (
          <div style={{ marginTop: 8 }}>
            <Text type="secondary" style={{ fontSize: '12px' }}>
              Found {groups.length} groups. Groups are filtered by Security and Microsoft 365 groups.
            </Text>
          </div>
        )}
      </Space>
    </Card>
  );
};

export default EntraGroupSelector;