#!/bin/bash
#
# test_ioctl_basic.sh
#
# 测试目标：验证 PT LKM 的基本 IOCTL 接口功能
#
# 测试流程：
# 1. 编译测试程序 test_ioctl_basic.c
# 2. 确保模块已加载
# 3. 运行测试程序验证 PT_IOC_GET_SIZE 命令
# 4. 检查测试结果
#
# 前置条件：
# - 模块 pt_trace_lkm.ko 必须已经加载
# - 设备节点 /dev/pt_trace 必须存在
# - 需要 root 权限执行
#
# 测试内容：
# - 设备文件是否可以正常打开
# - PT_IOC_GET_SIZE 命令是否正常工作
# - 返回的 buffer 大小是否正确（4GB）

set -e

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
TEST_BIN="$SCRIPT_DIR/test_ioctl_basic"

echo "=== PT LKM IOCTL Basic Test Script ==="
echo ""

# 步骤 1: 编译测试程序
echo "[1] Compiling test program..."
gcc -o "$TEST_BIN" "$SCRIPT_DIR/test_ioctl_basic.c" -I"$SCRIPT_DIR/../../../include"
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
    ls -l /dev/pt_trace
else
    echo "    ✗ Device node /dev/pt_trace not found"
    exit 1
fi
echo ""

# 步骤 4: 运行测试程序
echo "[4] Running test program..."
echo "----------------------------------------"
sudo "$TEST_BIN"
TEST_RESULT=$?
echo "----------------------------------------"
echo ""

# 步骤 5: 检查测试结果
if [ $TEST_RESULT -eq 0 ]; then
    echo "[5] Test result: PASSED ✓"
else
    echo "[5] Test result: FAILED ✗"
    exit 1
fi
echo ""

# 步骤 6: 显示内核日志（如果有相关输出）
echo "[6] Recent kernel messages:"
dmesg | tail -5 | grep "PT_LKM:" || echo "    (no recent PT_LKM messages)"
echo ""

echo "=== Test script completed successfully ==="
