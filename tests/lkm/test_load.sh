#!/bin/bash
# 测试模块加载和卸载

set -e

echo "=== Testing Module Load/Unload ==="

# 1. 加载模块
echo "[1] Loading module..."
sudo insmod ../../build/pt_trace.ko

# 2. 检查是否加载
echo "[2] Checking if loaded..."
if lsmod | grep -q pt_trace; then
    echo "    ✓ Module loaded"
else
    echo "    ✗ Module not found in lsmod"
    exit 1
fi

# 3. 检查设备节点
echo "[3] Checking device node..."
if [ -c /dev/pt_trace ]; then
    echo "    ✓ Device node exists"
    ls -l /dev/pt_trace
else
    echo "    ✗ Device node not created"
    sudo rmmod pt_trace
    exit 1
fi

# 4. 查看内核日志
echo "[4] Kernel messages:"
dmesg | tail -10 | grep "PT_LKM:" || echo "    (no PT_LKM messages)"

# 5. 卸载模块
echo "[5] Unloading module..."
sudo rmmod pt_trace

# 6. 检查是否卸载
echo "[6] Verifying unload..."
if lsmod | grep -q pt_trace; then
    echo "    ✗ Module still loaded"
    exit 1
else
    echo "    ✓ Module unloaded"
fi

# 7. 检查设备节点是否删除
if [ -e /dev/pt_trace ]; then
    echo "    ✗ Device node still exists"
    exit 1
else
    echo "    ✓ Device node removed"
fi

echo ""
echo "=== All tests PASSED ==="
