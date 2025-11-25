# PT-Trace: Intel Processor Trace for Linux

基于 Intel PT 硬件的用户态程序执行追踪系统，通过 Linux 内核模块实现进程级动态过滤和零拷贝数据采集。

## 项目组成

```
pt-trace/
├── src/              # Linux 内核模块 (LKM) 源码
├── include/          # 头文件（内核模块内部 + 用户态共享）
├── userspace/        # 用户态工具
├── tests/            # 测试套件
│   ├── basic/        # 基础测试
│   └── lkm/          # LKM 功能集成测试
└── build/            # 构建输出目录
```

### 核心组件

- **LKM (src/)**: 控制 Intel PT 硬件、管理 4GB 追踪缓冲区、实现 tracepoint 动态过滤
- **Userspace (userspace/)**: `pt_tracer` - Launch 模式追踪器，启动目标程序并收集 PT 数据
- **Tests (tests/)**: 完整的测试套件，覆盖 IOCTL 接口、硬件配置、数据采集

## 快速开始

### 1. 前置依赖

- Linux kernel >= 5.10（支持 VMA iterator）
- Intel CPU with PT support（检查：`cpuid -1 | grep -i "processor trace"`）
- 需要预留 4GB 物理内存（见下方配置）
- 编译依赖：`gcc`, `make`, `kernel-headers`

### 2. 配置物理内存预留

在 GRUB 配置中添加内核参数以预留 48GB 起始的 4GB 物理内存：

```bash
# 编辑 /etc/default/grub
GRUB_CMDLINE_LINUX="... memmap=4G\$0xC00000000"

# 更新 GRUB 配置
sudo update-grub  # Debian/Ubuntu
sudo grub2-mkconfig -o /boot/grub2/grub.cfg  # RHEL/CentOS

# 重启生效
sudo reboot
```

**说明**：`memmap=4G$0xC00000000` 表示从物理地址 48GB (0xC00000000) 开始预留 4GB 内存。该配置需与 `include/pt_config.h` 中的 `PT_OUTPUT_BASE_ADDR` 保持一致。

### 3. 编译

```bash
# 编译内核模块
make

# 编译用户态工具
cd userspace && make
```

### 4. 加载模块

```bash
sudo insmod build/pt_trace.ko
# 验证加载
lsmod | grep pt_trace
ls -l /dev/pt_trace
```

### 5. 运行追踪

```bash
# 追踪任意程序
sudo userspace/pt_tracer /bin/ls -la

# 追踪自定义程序
sudo userspace/pt_tracer ./your_program arg1 arg2
```

追踪数据将保存到 `pt_trace_<program>_<timestamp>.dat`。

## 架构说明

### 工作流程

```
用户态程序 (pt_tracer)
    ↓ fork & stop
[Target Process (CPU 4)]
    ↓ IOCTL: PT_IOC_ENABLE
内核模块 (LKM)
    ↓ 注册 tracepoint
sched_process_exec
    ↓ 捕获 execve
动态配置 CR3/Addr Filter
    ↓ 启动 PT 硬件
Intel PT Hardware → 4GB Buffer (48GB phys addr)
    ↑ mmap
用户态 mmap 读取 (零拷贝)
```

### 关键技术点

1. **动态过滤**：通过 `sched_process_exec` tracepoint 在目标进程 execve 时动态提取 CR3 和代码段地址
2. **零拷贝**：用户态通过 mmap 直接访问物理内存，无需数据拷贝
3. **Ring Buffer**：支持 4GB 环形缓冲区，自动处理回绕
4. **单核绑定**：目标进程强制运行在 CPU 4，简化跨核同步

## 配置说明

### 编译时配置 (`include/pt_config.h`)

```c
#define PT_OUTPUT_BASE_ADDR  0xC00000000ULL          // 48GB 物理地址
#define PT_OUTPUT_SIZE       (4ULL * 1024 * 1024 * 1024)  // 4GB
#define PT_TARGET_CPU        4                        // 目标 CPU

// PT 功能开关
#define PT_ENABLE_BRANCH    1    // 分支追踪
#define PT_ENABLE_CR3_FILTER 1   // 进程过滤
#define PT_ENABLE_ADDR_FILTER 1  // 地址过滤
```

**注意**：修改配置后需重新编译模块。


## 测试

```bash
# LKM 功能测试（需要加载模块）
cd tests/lkm
./test_load.sh                           # 模块加载/卸载
./01_ioctl_get_size/test_ioctl_basic.sh  # IOCTL 基础测试
./02_ioctl_get_offset/test_ioctl_get_offset.sh
./03_pt_enable_disable/test_pt_enable_disable.sh
./04_data_capture/test_data_capture.sh   # 完整数据采集测试
```

## 故障排查

### 模块加载失败

```bash
# 检查内核日志
dmesg | grep PT_LKM

# 常见问题：
# - "Cannot reserve memory" → 检查 memmap 内核参数是否正确配置
# - "Intel PT not supported" → CPU 不支持 PT
```

### 追踪数据为空

1. 检查目标进程是否成功绑定到 CPU 4：`taskset -cp <pid>`
2. 检查 PT 是否启用：`dmesg | grep "PT tracing started"`
3. 验证 CR3 过滤是否正确配置：`dmesg | grep "CR3 filter"`

### mmap 失败

- 确认物理内存预留生效：`dmesg | grep memmap`
- 检查是否有足够的虚拟地址空间（64 位系统）

## 限制

- **单核追踪**：目前仅支持单个 CPU 上的追踪（CPU 4）
- **Launch 模式**：仅支持从启动开始追踪，不支持 Attach 到运行中进程
- **无符号解析**：原始 PT 数据需后处理工具（如 `perf script`）解析

## 开发指南

### 添加新功能

1. 修改 `include/pt_ioctl.h` 添加新 IOCTL 命令
2. 在 `src/pt_device.c` 实现对应处理逻辑
3. 更新 `userspace/pt_tracer.c` 调用新接口
4. 添加测试到 `tests/lkm/`

### 调试技巧

```bash
# 实时查看内核日志
sudo dmesg -wH | grep PT_LKM

# 检查 MSR 寄存器（需要 msr-tools）
sudo rdmsr -p 4 0x570  # MSR_IA32_RTIT_CTL

# 查看 PT 能力
cpuid -1 -l 0x14 -s 0
```

## 参考资料

- [Intel PT 硬件文档](https://software.intel.com/content/www/us/en/develop/articles/processor-tracing.html)
- [Linux Kernel Tracepoint 机制](https://www.kernel.org/doc/html/latest/trace/tracepoints.html)

## 许可证

GPL-2.0

## 作者

Hubert-Yao@NJU
