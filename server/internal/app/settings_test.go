package app

import (
	"encoding/json"
	"testing"
)

func rule(signIn bool, mode string, minutes int) AskRule {
	return AskRule{SignIn: signIn, Unlock: UnlockSettings{Mode: mode, Minutes: minutes}}
}

// Settings stored by 2.7.0 and older have one unlock rule and a mode for
// Remote Desktop.
func TestUpgradeAskRules(t *testing.T) {
	s := parseSettings(`{"unlock":{"mode":"after_minutes","minutes":30},"remote_desktop":"always","policies":[
		{"id":"a","name":"A","groups":[{"id":"g"}],"unlock":{"mode":"never","minutes":15},"remote_desktop":"same"}]}`)
	p := s.Policies[0]
	for what, c := range map[string][2]AskRule{
		"default, at the computer": {s.AtComputer, rule(true, UnlockAfterMinutes, 30)},
		"default, Remote Desktop":  {s.OverRDP, rule(true, UnlockAlways, 30)},
		"policy, at the computer":  {p.AtComputer, rule(true, UnlockNever, 15)},
		"policy, Remote Desktop":   {p.OverRDP, rule(true, UnlockNever, 15)},
	} {
		if c[0] != c[1] {
			t.Errorf("%s: %+v, want %+v", what, c[0], c[1])
		}
	}
	// Saved in the new form only, and read back unchanged.
	raw, _ := json.Marshal(s)
	var m map[string]any
	_ = json.Unmarshal(raw, &m)
	if m["unlock"] != nil || m["remote_desktop"] != nil {
		t.Errorf("the old fields are still written: %s", raw)
	}
	if again := parseSettings(string(raw)); again.AtComputer != s.AtComputer || again.Policies[0].OverRDP != p.OverRDP {
		t.Errorf("read back: %+v", again)
	}
	if d := parseSettings(""); d.AtComputer != rule(true, UnlockAlways, 15) || d.OverRDP != d.AtComputer {
		t.Errorf("defaults: %+v", d)
	}
}

// Clients up to 2.7.0 must never ask less than the policy says.
func TestLegacyUnlock(t *testing.T) {
	strictness := func(u UnlockSettings) int { // minutes without being asked
		switch u.Mode {
		case UnlockAlways:
			return 0
		case UnlockNever:
			return 1 << 20
		}
		return u.Minutes
	}
	rules := []AskRule{rule(true, UnlockAlways, 15), rule(true, UnlockAfterMinutes, 10), rule(true, UnlockAfterMinutes, 60),
		rule(true, UnlockNever, 15), rule(false, UnlockAlways, 15)}
	for _, pc := range rules {
		for _, rdp := range rules {
			unlock, rdpAlways := Policy{AtComputer: pc, OverRDP: rdp}.LegacyUnlock()
			atPC, overRDP := strictness(unlock), strictness(unlock)
			if rdpAlways {
				overRDP = 0
			}
			if atPC > strictness(pc.unlock()) || overRDP > strictness(rdp.unlock()) {
				t.Errorf("computer %+v, Remote Desktop %+v: old clients get %+v, always over RDP %v", pc, rdp, unlock, rdpAlways)
			}
			if pc == rdp && (atPC != strictness(pc.unlock()) || overRDP != atPC) {
				t.Errorf("the same rule %+v at both places is not kept: %+v, %v", pc, unlock, rdpAlways)
			}
		}
	}
}

func TestPolicyFor(t *testing.T) {
	groups := func(ids ...string) (gs []PolicyGroup) {
		for _, id := range ids {
			gs = append(gs, PolicyGroup{ID: id})
		}
		return
	}
	ts := []PolicyMachine{{ID: "ts"}}
	s := DefaultSettings()
	s.Policies = []Policy{
		{Name: "broken"}, // neither groups nor machines: validate refuses it
		{Name: "admins on ts", Groups: groups("Admins"), Machines: ts, AtComputer: rule(true, UnlockAlways, 15)},
		{Name: "ts", Machines: ts, OverRDP: rule(true, UnlockAlways, 15)},
		{Name: "staff", Groups: groups("staff"), AtComputer: rule(true, UnlockAlways, 15)},
	}
	for _, c := range []struct {
		groups  []string
		machine string
		want    string
	}{
		{[]string{"admins"}, "ts", "admins on ts"},
		{[]string{"admins", "staff"}, "pc", "staff"},
		{[]string{"staff"}, "ts", "ts"},
		{nil, "ts", "ts"},
		{nil, "pc", DefaultPolicyName},
		{[]string{"admins"}, "", DefaultPolicyName},
	} {
		if p := s.PolicyFor(c.groups, c.machine); p.Name != c.want {
			t.Errorf("%v on %q: policy %q, want %q", c.groups, c.machine, p.Name, c.want)
		}
	}
	// The administrators are asked at the screen of ts, so "nobody is" must not be said.
	if !s.anyoneAsked("ts", PlaceComputer) {
		t.Error("the group's policy for ts is overlooked")
	}
	s.Policies = s.Policies[2:]
	if s.anyoneAsked("ts", PlaceComputer) || !s.anyoneAsked("ts", PlaceRDP) || !s.anyoneAsked("pc", PlaceComputer) {
		t.Error("ts asks over Remote Desktop only, pc everywhere")
	}
}
