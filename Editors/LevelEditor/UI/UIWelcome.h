#pragma once

// Card over an empty viewport: recent levels and the first steps
class UIWelcome
{
public:
	void Draw();

private:
	float m_Phase = 0.f;
	bool m_Dismissed = false;
};
