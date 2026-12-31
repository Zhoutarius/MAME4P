// license:BSD-3-Clause
/***************************************************************************

    runahead.cpp

    Run-ahead (-run_ahead <frames>): hides a system's own input lag.

    Many systems take a frame or more to react to a control. Every displayed
    frame, the state of the real timeline is loaded, one frame is run with the
    newest inputs and saved again, and the frames after it are run ahead with
    those inputs held. Only the last one is shown and heard, so a reaction the
    system would show n frames from now is on screen at once.

    With n frames ahead every displayed frame costs n + 1 emulated ones.

    It uses the state handling of the rollback sessions (see rollback.h).

***************************************************************************/

#include "emu.h"
#include "rollback.h"

#include "drivenum.h"
#include "emuopts.h"

#include <algorithm>
#include <string>
#include <vector>


namespace {

class run_ahead : public rollback_session
{
public:
	run_ahead(running_machine &machine, int frames);

	virtual void frame_inputs() override;
	virtual void post_timeslice() override;
	virtual bool fixes_settings() const override { return false; }
	virtual bool samples_ports() const override { return !m_resim; }
	virtual bool plugin_frame() const override { return !m_active || m_real_frame; }
	virtual void timeline_changed() override { m_have_real = false; }
	virtual bool loading() const override { return m_loading; }

private:
	// saves fail while a system has anonymous timers pending: for this many frames in a row, give up
	static constexpr int MAX_FAILURES = 120;

	virtual u32 frame_word(int player, s64 frame) const override { return 0; }
	virtual void resim_frame_done() override { m_real_frame = false; }
	// state may be computed while drawing: the frame that is kept is always drawn
	virtual bool resim_draws(s64 frame) const override { return m_real_frame; }

	void apply_inputs();
	bool save_real();

	int const m_frames;
	bool m_active = true;
	bool m_have_real = false;       // m_real is the state to go back to
	bool m_real_frame = false;      // running the one frame that is kept
	bool m_loading = false;
	int m_failures = 0;
	std::vector<u8> m_real;
	std::vector<ioport_value> m_inputs;
};


run_ahead::run_ahead(running_machine &machine, int frames)
	: rollback_session(machine, false)
	, m_frames(frames)
	, m_real(m_state_size)
{
	for (auto &port : machine.ioport().ports())
		m_ports.push_back(port.second.get());
	m_inputs.resize(m_ports.size());
	osd_printf_verbose("Run-ahead: %d frames, state of %u bytes\n", m_frames, unsigned(m_state_size));
}

void run_ahead::frame_inputs()
{
	// the controls are read once per displayed frame, and held in the frames run ahead
	m_frame_ended = true;
	if (!m_resim)
		for (size_t i = 0; i < m_ports.size(); i++)
			m_inputs[i] = m_ports[i]->live().digital;
}

// after a load the devices driven by port fields have the lines of the loaded state
void run_ahead::apply_inputs()
{
	auto dis = m_machine.disable_side_effects();
	for (size_t i = 0; i < m_ports.size(); i++)
	{
		ioport_port &port = *m_ports[i];
		port.live().digital = m_inputs[i];
		if (!port.live().writelist.empty())
		{
			ioport_value const value = port.read();
			for (auto &dyn : port.live().writelist)
				if (dyn.field().type() != IPT_OUTPUT)
					dyn.write(value);
		}
	}
}

bool run_ahead::save_real()
{
	m_have_real = m_machine.scheduler().can_save() && (m_machine.save().write_buffer(m_real.data(), m_real.size()) == STATERR_NONE);
	if (m_have_real)
		m_failures = 0;
	else if (++m_failures >= MAX_FAILURES)
	{
		m_active = false;
		m_machine.popmessage("Run-ahead is off: this system's state can't be saved often enough");
		osd_printf_warning("Run-ahead is off: this system's state can't be saved often enough\n");
	}
	return m_have_real;
}

void run_ahead::post_timeslice()
{
	if (!m_frame_ended)
		return;
	m_frame_ended = false;
	if (!m_active || m_machine.exit_pending() || m_machine.hard_reset_pending())
		return;

	if (m_have_real)
	{
		m_loading = true;
		save_error const error = m_machine.save().read_buffer(m_real.data(), m_real.size());
		m_loading = false;
		if (error != STATERR_NONE)
			throw emu_fatalerror("Run-ahead: the state saved a frame ago can't be loaded");
		apply_inputs();
		m_real_frame = true;
		run_frames(0, 1);
		m_real_frame = false;
	}

	// at the start, or after a reset or a loaded state, what is running becomes the real timeline
	if (save_real() && m_frames > 1)
		run_frames(1, m_frames);
	m_frame_ended = false;
}

} // anonymous namespace


std::unique_ptr<rollback_session> create_run_ahead(running_machine &machine)
{
	const emu_options &options = machine.options();
	int const frames = std::clamp(options.run_ahead(), 0, 4);
	if (!frames)
		return nullptr;

	const char *reason = nullptr;
	if (&machine.system() == &GAME_NAME(___empty))
		return nullptr;
	else if (!machine.save().supported())
		reason = "this system doesn't support save states";
	else if (machine.debug_flags & DEBUG_FLAG_ENABLED)
		reason = "the debugger is enabled";
	else if (*options.record() || *options.playback())
		reason = "inputs are being recorded or played back";
	else if (image_interface_enumerator(machine.root_device()).first())
		reason = "this system has media that can be written to";
	else
		for (auto &port : machine.ioport().ports())
			for (ioport_field &field : port.second->fields())
				if (field.is_analog())
					reason = "this system has analog controls";
	if (reason)
	{
		machine.popmessage("Run-ahead is off: %s", reason);
		osd_printf_warning("Run-ahead is off: %s\n", reason);
		return nullptr;
	}
	return std::make_unique<run_ahead>(machine, frames);
}
