#ifndef ENGINE_SPRITES_ANIMATION_H
#define ENGINE_SPRITES_ANIMATION_H

struct CollisionBox {
	std::string Name;
	int Left = 0;
	int Top = 0;
	int Right = 0;
	int Bottom = 0;
};
struct AnimFrame {
	int X;
	int Y;
	int Width;
	int Height;
	int OffsetX;
	int OffsetY;
	size_t SheetNumber;
	int Duration;
	int BufferOffset;
	int Advance;

	std::vector<CollisionBox> Boxes;
};
struct Animation {
	char* Name;
	int AnimationSpeed;
	int FrameToLoop;
	int Flags;
	vector<AnimFrame> Frames;
	int FrameListOffset;
	int FrameCount;
};
struct Animator {
	vector<AnimFrame> Frames;
	int Sprite = -1;
	int CurrentAnimation = -1;
	int CurrentFrame = -1;
	int PrevAnimation = 0;
	int AnimationSpeed = 0;
	int AnimationTimer = 0;
	int Duration = 0;
	int FrameCount = 0;
	int LoopIndex = 0;
	int RotationStyle = 0;
	Uint32 UnloadPolicy = 0;
	bool IsLooping = true;
	bool Update = true;
	bool Ended = false;
};

enum {
	ROTSTYLE_NONE = 0,
	ROTSTYLE_FULL = 1,
	ROTSTYLE_45DEG = 2,
	ROTSTYLE_90DEG = 3,
	ROTSTYLE_180DEG = 4,
	ROTSTYLE_STATICFRAMES = 5,
};

#endif /* ENGINE_SPRITES_ANIMATION_H */
