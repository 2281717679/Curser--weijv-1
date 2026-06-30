#!/usr/bin/env python3
"""
CMax Tracker 结果可视化脚本

用法:
    python plot_results.py <result_csv_file>
    
功能:
    1. 绘制速度-时间曲线 (v-t curve)
    2. 绘制位移-时间曲线 (d-t curve)
    3. 绘制2D运动轨迹
    4. 绘制X-Y速度分量
    5. 绘制方差变化
    6. 保存高质量图片
"""

import numpy as np
import matplotlib.pyplot as plt
import pandas as pd
import sys
import os
from matplotlib.gridspec import GridSpec

def load_data(filepath):
    """加载CSV数据"""
    try:
        df = pd.read_csv(filepath)
        print(f"成功加载 {len(df)} 条记录")
        print(f"数据列: {list(df.columns)}")
        return df
    except Exception as e:
        print(f"加载文件失败: {e}")
        return None

def plot_comprehensive(df, output_prefix):
    """绘制综合分析图"""
    
    # 创建大图
    fig = plt.figure(figsize=(16, 12))
    gs = GridSpec(3, 2, figure=fig, hspace=0.3, wspace=0.3)
    
    # 1. 合速度-时间曲线
    ax1 = fig.add_subplot(gs[0, 0])
    ax1.plot(df['time_s'], df['speed_pps'], 'g-', linewidth=1, label='Speed')
    ax1.fill_between(df['time_s'], df['speed_pps'], alpha=0.3, color='green')
    ax1.set_xlabel('Time (s)')
    ax1.set_ylabel('Speed (px/s)')
    ax1.set_title('Speed vs Time')
    ax1.grid(True, alpha=0.3)
    ax1.legend()
    
    # 2. X-Y 速度分量
    ax2 = fig.add_subplot(gs[0, 1])
    ax2.plot(df['time_s'], df['vx_pps'], 'b-', linewidth=1, label='vx (X-velocity)')
    ax2.plot(df['time_s'], df['vy_pps'], 'r-', linewidth=1, label='vy (Y-velocity)')
    ax2.set_xlabel('Time (s)')
    ax2.set_ylabel('Velocity (px/s)')
    ax2.set_title('Velocity Components')
    ax2.grid(True, alpha=0.3)
    ax2.legend()
    
    # 3. 方差变化
    ax3 = fig.add_subplot(gs[1, 0])
    ax3.plot(df['time_s'], df['variance'], 'm-', linewidth=1)
    ax3.axhline(y=0.1, color='r', linestyle='--', alpha=0.5, label='Threshold (0.1)')
    ax3.set_xlabel('Time (s)')
    ax3.set_ylabel('Variance (IWE Contrast)')
    ax3.set_title('Contrast Maximization Variance')
    ax3.grid(True, alpha=0.3)
    ax3.legend()
    
    # 4. 事件数量
    ax4 = fig.add_subplot(gs[1, 1])
    ax4.bar(df['time_s'], df['event_count'], width=0.01, alpha=0.6, color='gray')
    ax4.set_xlabel('Time (s)')
    ax4.set_ylabel('Event Count per Batch')
    ax4.set_title('Event Rate')
    ax4.grid(True, alpha=0.3)
    
    # 5. X 位移
    ax5 = fig.add_subplot(gs[2, 0])
    ax5.plot(df['time_s'], df['displacement_x_um'], 'b-', linewidth=1.5)
    ax5.set_xlabel('Time (s)')
    ax5.set_ylabel('Displacement (μm)')
    ax5.set_title('X-Direction Displacement')
    ax5.grid(True, alpha=0.3)
    
    # 6. Y 位移
    ax6 = fig.add_subplot(gs[2, 1])
    ax6.plot(df['time_s'], df['displacement_y_um'], 'r-', linewidth=1.5)
    ax6.set_xlabel('Time (s)')
    ax6.set_ylabel('Displacement (μm)')
    ax6.set_title('Y-Direction Displacement')
    ax6.grid(True, alpha=0.3)
    
    plt.suptitle('CMax Tracker - Motion Analysis Results', fontsize=16, fontweight='bold')
    
    # 保存
    output_path = f"{output_prefix}_comprehensive.png"
    plt.savefig(output_path, dpi=300, bbox_inches='tight')
    print(f"综合分析图已保存: {output_path}")
    
    plt.show()

def plot_trajectory(df, output_prefix):
    """绘制2D运动轨迹"""
    
    fig, ax = plt.subplots(figsize=(10, 10))
    
    # 绘制轨迹
    scatter = ax.scatter(df['displacement_x_um'], df['displacement_y_um'], 
                        c=df['time_s'], cmap='viridis', s=10, alpha=0.6)
    ax.plot(df['displacement_x_um'], df['displacement_y_um'], 
            'b-', linewidth=0.8, alpha=0.5)
    
    # 标记起点和终点
    ax.scatter(df['displacement_x_um'].iloc[0], df['displacement_y_um'].iloc[0], 
              color='green', s=100, marker='o', label='Start', zorder=5)
    ax.scatter(df['displacement_x_um'].iloc[-1], df['displacement_y_um'].iloc[-1], 
              color='red', s=100, marker='s', label='End', zorder=5)
    
    # 颜色条（时间）
    cbar = plt.colorbar(scatter, ax=ax)
    cbar.set_label('Time (s)')
    
    ax.set_xlabel('X Displacement (μm)')
    ax.set_ylabel('Y Displacement (μm)')
    ax.set_title('2D Motion Trajectory')
    ax.legend()
    ax.grid(True, alpha=0.3)
    ax.set_aspect('equal')
    
    # 保存
    output_path = f"{output_prefix}_trajectory.png"
    plt.savefig(output_path, dpi=300, bbox_inches='tight')
    print(f"轨迹图已保存: {output_path}")
    
    plt.show()

def print_statistics(df):
    """打印统计信息"""
    
    print("\n" + "="*60)
    print("统计分析")
    print("="*60)
    
    # 速度统计
    print(f"\n速度统计 (px/s):")
    print(f"  平均速度: {df['speed_pps'].mean():.2f}")
    print(f"  最大速度: {df['speed_pps'].max():.2f}")
    print(f"  最小速度: {df['speed_pps'].min():.2f}")
    print(f"  速度标准差: {df['speed_pps'].std():.2f}")
    
    # X速度
    print(f"\nX方向速度 (px/s):")
    print(f"  平均值: {df['vx_pps'].mean():.2f}")
    print(f"  范围: [{df['vx_pps'].min():.2f}, {df['vx_pps'].max():.2f}]")
    
    # Y速度
    print(f"\nY方向速度 (px/s):")
    print(f"  平均值: {df['vy_pps'].mean():.2f}")
    print(f"  范围: [{df['vy_pps'].min():.2f}, {df['vy_pps'].max():.2f}]")
    
    # 位移
    print(f"\n最终位移 (μm):")
    print(f"  X方向: {df['displacement_x_um'].iloc[-1]:.2f}")
    print(f"  Y方向: {df['displacement_y_um'].iloc[-1]:.2f}")
    print(f"  合位移: {np.sqrt(df['displacement_x_um'].iloc[-1]**2 + df['displacement_y_um'].iloc[-1]**2):.2f}")
    
    # 方差统计
    print(f"\n方差统计:")
    print(f"  平均方差: {df['variance'].mean():.4f}")
    print(f"  最大方差: {df['variance'].max():.4f}")
    valid_count = (df['variance'] > 0.1).sum()
    print(f"  有效估计比例 (方差>0.1): {valid_count}/{len(df)} ({100*valid_count/len(df):.1f}%)")
    
    # 时间
    print(f"\n时间统计:")
    print(f"  总时长: {df['time_s'].max():.2f} s")
    print(f"  批次数: {len(df)}")
    print(f"  平均批次间隔: {df['time_s'].diff().mean()*1000:.2f} ms")
    
    # 事件统计
    print(f"\n事件统计:")
    print(f"  平均批次事件数: {df['event_count'].mean():.0f}")
    print(f"  总事件数: {df['event_count'].sum()}")
    
    print("\n" + "="*60)

def main():
    if len(sys.argv) < 2:
        print("用法: python plot_results.py <result_csv_file>")
        print("示例: python plot_results.py data_cmax_result.csv")
        sys.exit(1)
    
    csv_file = sys.argv[1]
    
    if not os.path.exists(csv_file):
        print(f"错误: 文件不存在: {csv_file}")
        sys.exit(1)
    
    # 生成输出前缀
    output_prefix = csv_file.rsplit('.', 1)[0]
    
    print(f"\n处理文件: {csv_file}\n")
    
    # 加载数据
    df = load_data(csv_file)
    if df is None:
        sys.exit(1)
    
    # 打印统计
    print_statistics(df)
    
    # 绘制图表
    print("\n正在生成图表...")
    plot_comprehensive(df, output_prefix)
    plot_trajectory(df, output_prefix)
    
    print(f"\n所有结果已保存到前缀: {output_prefix}_*.png")

if __name__ == '__main__':
    main()
