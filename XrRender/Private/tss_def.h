#ifndef TSS_DEF_H
#define TSS_DEF_H

#pragma once

class SimulatorStates
{
private:
	struct State
	{
		u32 type; // 0=RS, 1=TSS
		u32 v1, v2, v3;

		IC void set_RS(u32 a, u32 b)
		{
			type = 0;
			v1 = a;
			v2 = b;
			v3 = 0;
		}
		IC void set_TSS(u32 a, u32 b, u32 c)
		{
			type = 1;
			v1 = a;
			v2 = b;
			v3 = c;
		}
		IC void set_SAMP(u32 a, u32 b, u32 c)
		{
			type = 2;
			v1 = a;
			v2 = b;
			v3 = c;
		}
	};

private:
	xr_vector<State> States;

public:
	// Inspect a compiled pass without applying it to the render device.
	bool get_RS(u32 name, u32& value) const
	{
		for (const auto& state : States)
			if (state.type == 0 && state.v1 == name) { value = state.v2; return true; }
		return false;
	}
	bool get_TSS(u32 stage, u32 name, u32& value) const
	{
		for (const auto& state : States)
			if (state.type == 1 && state.v1 == stage && state.v2 == name) { value = state.v3; return true; }
		return false;
	}
	void set_RS(u32 a, u32 b);
	void set_TSS(u32 a, u32 b, u32 c);
	void set_SAMP(u32 a, u32 b, u32 c);
	BOOL equal(SimulatorStates &S);
	void clear();
	IDirect3DStateBlock9 *record();
#if defined(USE_DX10) || defined(USE_DX11)
	void UpdateState(dx10State &state) const;
	void UpdateDesc(D3D_RASTERIZER_DESC &desc) const;
	void UpdateDesc(D3D_DEPTH_STENCIL_DESC &desc) const;
	void UpdateDesc(D3D_BLEND_DESC &desc) const;
	void UpdateDesc(D3D_SAMPLER_DESC descArray[D3D_COMMONSHADER_SAMPLER_SLOT_COUNT], bool SamplerUsed[D3D_COMMONSHADER_SAMPLER_SLOT_COUNT], int iBaseSamplerIndex) const;
#endif //	USE_DX10
};
#endif
