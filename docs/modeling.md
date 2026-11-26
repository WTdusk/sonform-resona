# Resona 模型说明

Resona 用阻尼模态合成水晶颂钵的主音、非整数倍泛音与长衰减。模型对七只钵分别拟合，以 MIDI 60、62、64、65、67、69、71 为音高锚点，其余音符使用最近的锚点移调。

短敲录音用于估计模态频率与指数衰减。持续摩擦录音用于估计起振速度和近邻共振。近邻模态的频差产生拍频，立体声宽度控制它们的声像分布。Rub 使用录音标定的持续激励。慢衰减包含录音时长以外的外推。

拟合参考为 Crystal Singing Bowls Kontakt 的敲击与持续奏法录音。Crystal Tones 录音用于听感对照。仓库与安装包分发[拟合后的数值参数](../Projects/Crystal%20Bowl%20Modeling/src/BowlProfiles.h)。原始录音、采样工程及参考素材仅用于离线开发。

[拟合脚本](../Projects/Crystal%20Bowl%20Modeling/tools/fit_profiles.py)使用 Python、NumPy 和 SciPy。拥有相应录音时，可通过 `--samples` 指定本地目录。常规构建直接使用随源码提供的参数头文件。
