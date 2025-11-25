#!/bin/bash
#
# test_ioctl_get_offset.sh
#
# 测试目标：验证 PT_IOC_GET_OFFSET 命令（读取 PT buffer 当前写入偏移量）
#
# 测试流程：
# 1. 编译测试程序 test_ioctl_get_offset.c
# 2. 确保模块已加载
# 3. 运行测试程序验证 PT_IOC_GET_OFFSET 命令
# 4. 检查测试结果和内核日志
#
# 前置条件：
# - 模块 pt_trace_lkm.ko 必须已经加载
# - 设备节点 /dev/pt_trace 必须存在
# - 需要 root 权限执行
# - Target CPU (CPU 4) 必须在线
#
# 测试内容：
# - PT_IOC_GET_OFFSET 命令是否正常工作
# - 跨 CPU MSR 读取（rdmsr_on_cpu）是否正常
# - 读取 MSR_IA32_RTIT_OUTPUT_MASK 是否成功
# - PT 未启用时的偏移量值（预期为 0 或不确定值）
#
# 技术细节：
# - 此测试验证从 CPU 4 读取 MSR 寄存器的能力
# - 不需要启用 PT tracing
# - 测试内核驱动的 MSR 访问权限和跨 CPU 通信

set -e

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
TEST_BIN="$SCRIPT_DIR/test_ioctl_get_offset"
TARGET_CPU=4

echo "=== PT LKM IOCTL GET_OFFSET Test Script ==="
echo ""

# 步骤 1: 编译测试程序
echo "[1] Compiling test program..."
gcc -o "$TEST_BIN" "$SCRIPT_DIR/test_ioctl_get_offset.c" -I"$SCRIPT_DIR/../../include"
if [ $? -eq 0 ]; then
    echo "    ✓ Compilation successful"
else
    echo "    ✗ Compilation failed"
    exit 1
fi
echo ""

# 步骤 2: 检查模块是否加载
echo "[2] Checking if module is loaded..."
if lsmod | grep -q pt_trace; then
    echo "    ✓ Module pt_trace is loaded"
else
    echo "    ✗ Module pt_trace is not loaded"
    echo "    Please load the module first: sudo insmod build/pt_trace.ko"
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

# 步骤 4: 检查目标 CPU 是否在线
echo "[4] Checking target CPU (CPU $TARGET_CPU)..."
if [ -e /sys/devices/system/cpu/cpu$TARGET_CPU/online ]; then
    CPU_STATUS=$(cat /sys/devices/system/cpu/cpu$TARGET_CPU/online)
    if [ "$CPU_STATUS" = "1" ]; then
        echo "    ✓ CPU $TARGET_CPU is online"
    else
        echo "    ✗ CPU $TARGET_CPU is offline"
        echo "    This test requires CPU $TARGET_CPU to be online"
        exit 1
    fi
else
    echo "    ✗ CPU $TARGET_CPU does not exist"
    echo "    Available CPUs:"
    ls /sys/devices/system/cpu/ | grep -E "cpu[0-9]+" | sort -V
    exit 1
fi
echo ""

# 步骤 5: 运行测试程序
echo "[5] Running test program..."
echo "----------------------------------------"
sudo "$TEST_BIN"
TEST_RESULT=$?
echo "----------------------------------------"
echo ""

# 步骤 6: 检查测试结果
if [ $TEST_RESULT -eq 0 ]; then
    echo "[6] Test result: PASSED ✓"
else
    echo "[6] Test result: FAILED ✗"
    exit 1
fi
echo ""

# 步骤 7: 显示内核日志
echo "[7] Recent kernel messages:"
dmesg | tail -10 | grep "PT_LKM:" || echo "    (no recent PT_LKM messages)"
echo ""

echo "=== Test script completed successfully ==="
echo ""
echo "Summary:"
echo "- PT_IOC_GET_OFFSET command works correctly"
echo "- Cross-CPU MSR read mechanism is functional"
echo "- Driver can access MSR registers on target CPU"
