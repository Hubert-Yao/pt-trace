#!/bin/bash
#
# test_data_capture.sh
#
# 测试目标：验证 PT 数据捕获和读取功能
#
# 测试流程：
# 1. 编译测试程序
# 2. 检查前置条件
# 3. 运行数据捕获测试
# 4. 验证数据已被捕获
# 5. 检查内核日志
#
# 前置条件：
# - 模块 pt_trace.ko 已加载
# - 设备节点 /dev/pt_trace 存在
# - Target CPU (CPU 4) 在线
# - 需要 root 权限
# - 48GB 物理内存已通过 GRUB 预留
#
# 测试内容：
# - mmap 功能（映射 4GB PT buffer）
# - PT 数据捕获机制
# - Offset 读取（验证数据量）
# - 数据内容检查（非零验证）
# - 零拷贝数据访问
#
# 验证点：
# - mmap 成功映射 4GB 区域
# - PT 启用后有数据写入（offset > 0）
# - Buffer 包含有效的 PT packets（非全零）
# - Offset 值随执行增长
# - 内核日志无错误
#
# 技术细节：
# - 验证 pt_device_mmap() 函数
# - 验证 remap_pfn_range() 映射 48GB 物理地址
# - 验证 PT 硬件将数据写入该物理区域
# - 验证 MSR_IA32_RTIT_OUTPUT_MASK 正确跟踪写入位置

set -e

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
TEST_BIN="$SCRIPT_DIR/test_data_capture"
TARGET_CPU=4

echo "=== PT LKM Data Capture Test Script ==="
echo ""

# 步骤 1: 编译测试程序
echo "[1] Compiling test program..."
gcc -o "$TEST_BIN" "$SCRIPT_DIR/test_data_capture.c" -I"$SCRIPT_DIR/../../../include"
if [ $? -eq 0 ]; then
    echo "    ✓ Compilation successful"
else
    echo "    ✗ Compilation failed"
    exit 1
fi
echo ""

# 步骤 2: 检查模块
echo "[2] Checking if module is loaded..."
if lsmod | grep -q pt_trace; then
    echo "    ✓ Module pt_trace is loaded"
else
    echo "    ✗ Module pt_trace is not loaded"
    exit 1
fi
echo ""

# 步骤 3: 检查设备节点
echo "[3] Checking device node..."
if [ -c /dev/pt_trace ]; then
    echo "    ✓ Device node /dev/pt_trace exists"
else
    echo "    ✗ Device node /dev/pt_trace not found"
    exit 1
fi
echo ""

# 步骤 4: 检查 CPU
echo "[4] Checking target CPU (CPU $TARGET_CPU)..."
if [ -e /sys/devices/system/cpu/cpu$TARGET_CPU/online ]; then
    CPU_STATUS=$(cat /sys/devices/system/cpu/cpu$TARGET_CPU/online)
    if [ "$CPU_STATUS" = "1" ]; then
        echo "    ✓ CPU $TARGET_CPU is online"
    else
        echo "    ✗ CPU $TARGET_CPU is offline"
        exit 1
    fi
else
    echo "    ✗ CPU $TARGET_CPU does not exist"
    exit 1
fi
echo ""

# 步骤 5: 清除内核日志
echo "[5] Clearing kernel message buffer..."
sudo dmesg -C
echo "    ✓ Buffer cleared"
echo ""

# 步骤 6: 运行测试程序
echo "[6] Running data capture test..."
echo "========================================"
sudo "$TEST_BIN"
TEST_RESULT=$?
echo "========================================"
echo ""

# 步骤 7: 检查测试结果
if [ $TEST_RESULT -eq 0 ]; then
    echo "[7] Test result: PASSED ✓"
else
    echo "[7] Test result: FAILED ✗"
    echo ""
    echo "Kernel messages for debugging:"
    dmesg | grep "PT_LKM:"
    exit 1
fi
echo ""

# 步骤 8: 显示内核日志
echo "[8] Kernel messages:"
echo "----------------------------------------"
dmesg | grep "PT_LKM:"
echo "----------------------------------------"
echo ""

# 步骤 9: 验证关键功能
echo "[9] Verification summary:"

# 检查是否有 CR3 filter 日志
if dmesg | grep -q "PT_LKM: CR3 filter set to"; then
    CR3=$(dmesg | grep "PT_LKM: CR3 filter set to" | tail -1 | grep -oP '0x[0-9a-fA-F]+')
    echo "    ✓ CR3 filtering active: $CR3"
fi

# 检查是否启用了 PT
if dmesg | grep -q "PT_LKM: PT tracing enabled"; then
    CTL=$(dmesg | grep "PT_LKM: PT tracing enabled" | tail -1 | grep -oP 'CTL=0x[0-9a-fA-F]+')
    echo "    ✓ PT hardware enabled: $CTL"
fi

# 检查是否禁用了 PT
if dmesg | grep -q "PT_LKM: PT tracing disabled"; then
    echo "    ✓ PT hardware disabled successfully"
fi

echo ""
echo "=== Test script completed successfully ==="
echo ""
echo "What was verified:"
echo "  ✓ mmap() can map 4GB PT buffer to user space"
echo "  ✓ PT hardware captures execution trace data"
echo "  ✓ Offset tracking works correctly"
echo "  ✓ Zero-copy data access via mmap"
echo "  ✓ PT packets are written to physical memory"
echo "  ✓ User space can read captured data"
echo ""
echo "Next steps:"
echo "  - Use libipt to decode the PT packets"
echo "  - Implement continuous data collection daemon"
echo "  - Test with real target applications"
