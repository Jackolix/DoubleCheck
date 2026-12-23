package httpapi

import (
	"bytes"
	"context"
	"errors"
	"strings"
	"time"

	"github.com/Jackolix/DoubleCheck/server/internal/api"
	"github.com/Jackolix/DoubleCheck/server/internal/app"
	"github.com/Jackolix/DoubleCheck/server/internal/otp"
	"github.com/Jackolix/DoubleCheck/server/internal/store"
)

// clientFailure turns an app.ClientFailure into the (success=false) fields
// every client response carries. Other errors are returned unchanged.
func clientFailure(err error) (code, msg string, ok bool) {
	var cf *app.ClientFailure
	if errors.As(err, &cf) {
		return cf.Code, cf.Message, true
	}
	return "", "", false
}

func (h *Handler) ClientRegister(ctx context.Context, req api.ClientRegisterRequestObject) (api.ClientRegisterResponseObject, error) {
	b := req.Body
	ri := info(ctx)
	reg, err := h.app.RegisterMachine(ctx, app.RegisterInput{EnrollmentToken: deref(b.EnrollmentToken),
		MachineGUID: b.MachineGuid, Hostname: b.Hostname, OSVersion: deref(b.OsVersion),
		ClientVersion: deref(b.CredentialProviderVersion), IP: firstNonEmpty(ri.IP, deref(b.IpAddress)),
		TPMAvailable: deref(b.TpmAvailable)})
	if code, msg, ok := clientFailure(err); ok {
		return api.ClientRegister200JSONResponse{Success: false, Error: &code, Message: &msg}, nil
	}
	if err != nil {
		return nil, err
	}
	cfg := clientConfig(reg.Config)
	return api.ClientRegister200JSONResponse{Success: true, Message: ptr("Machine registered"), MachineId: &reg.Machine.ID,
		ClientSecret: &reg.Credential, ServerConfig: &cfg}, nil
}

// account reads the Windows account fields of a client request.
func account(username string, domain *string, typ *api.AccountType, sid *string, lapsManaged *bool) app.Account {
	acc := app.Account{Username: username, Domain: deref(domain), SID: deref(sid), LAPSManaged: deref(lapsManaged)}
	if typ != nil {
		acc.Type = string(*typ)
	}
	return acc
}

func firstNonEmpty(vals ...string) string {
	for _, v := range vals {
		if v != "" {
			return v
		}
	}
	return ""
}

func (h *Handler) ClientHeartbeat(ctx context.Context, req api.ClientHeartbeatRequestObject) (api.ClientHeartbeatResponseObject, error) {
	b := req.Body
	c, err := h.app.Heartbeat(ctx, machineFrom(ctx), app.HeartbeatInput{Hostname: deref(b.Hostname),
		OSVersion: deref(b.OsVersion), ClientVersion: deref(b.CredentialProviderVersion),
		IP: firstNonEmpty(info(ctx).IP, deref(b.IpAddress)), TPMAvailable: b.TpmAvailable})
	if err != nil {
		return nil, err
	}
	return api.ClientHeartbeat200JSONResponse{Success: true, ServerConfig: clientConfig(c)}, nil
}

func (h *Handler) ClientConfig(ctx context.Context, _ api.ClientConfigRequestObject) (api.ClientConfigResponseObject, error) {
	return api.ClientConfig200JSONResponse{Success: true, ServerConfig: clientConfig(h.app.Config(machineFrom(ctx)))}, nil
}

func (h *Handler) ClientUpdate(ctx context.Context, req api.ClientUpdateRequestObject) (api.ClientUpdateResponseObject, error) {
	b := req.Body
	o, err := h.app.CheckUpdate(ctx, machineFrom(ctx), app.UpdateCheck{ClientVersion: b.ClientVersion,
		FailedVersion: deref(b.FailedVersion), Error: deref(b.Error), IP: info(ctx).IP})
	if err != nil {
		return nil, err
	}
	out := api.ClientUpdate200JSONResponse{Success: true, CheckMinutes: o.CheckMinutes}
	if o.Manifest != nil {
		out.Manifest, out.Signature = &o.Manifest, &o.Signature
	}
	return out, nil
}

func (h *Handler) ClientUpdateMsi(_ context.Context, _ api.ClientUpdateMsiRequestObject) (api.ClientUpdateMsiResponseObject, error) {
	msi, err := h.app.ClientMSIFile()
	if err != nil {
		return nil, err
	}
	return api.ClientUpdateMsi200ApplicationoctetStreamResponse{Body: bytes.NewReader(msi), ContentLength: int64(len(msi))}, nil
}

func (h *Handler) ClientUserStatus(ctx context.Context, req api.ClientUserStatusRequestObject) (api.ClientUserStatusResponseObject, error) {
	b := req.Body
	st, err := h.app.UserStatus(ctx, machineFrom(ctx), account(b.Username, b.Domain, b.AccountType, b.Sid, b.LapsManaged), string(deref(b.Place)))
	if code, msg, ok := clientFailure(err); ok {
		return api.ClientUserStatus200JSONResponse{Success: false, Error: &code, Message: &msg}, nil
	}
	if err != nil {
		return nil, err
	}
	unlock, rdpAlways := st.Policy.LegacyUnlock()
	rdpMode := api.RemoteDesktopModeSame
	if rdpAlways {
		rdpMode = api.RemoteDesktopModeAlways
	}
	pc, rdp := st.Policy.AtComputer, st.Policy.OverRDP
	out := api.ClientUserStatus{Success: true, UserExists: st.User != nil, TwofaEnabled: st.TwoFA,
		HasRegisteredMethod: len(st.Methods) > 0, RequireSetup: st.RequireSetup, CanEnroll: st.CanEnroll, CanAddMethods: st.CanAddMethods,
		CanSkipSetup: st.CanSkipSetup, SetupDaysLeft: st.SetupDaysLeft,
		IsLocked: st.Locked, LockedUntil: st.LockedUntil, EnforcementMode: api.Enforcement(st.Policy.Enforcement),
		AvailableMethods: []api.ClientMethodInfo{}, AllowedMethodTypes: []api.MethodType{}, ShowOtpField: true,
		SeamlessAuth: st.SeamlessAuth, TouchPolicy: api.TouchPolicy(st.TouchPolicy), OfflineEnabled: st.Policy.Offline.Enabled,
		LocalSecretAllowed: st.LocalSecretAllowed, TechnicianRequired: st.Technician,
		UnlockMode: api.UnlockMode(unlock.Mode), UnlockMinutes: unlock.Minutes, RemoteDesktopMode: rdpMode,
		ComputerSignIn: pc.SignIn, ComputerUnlockMode: api.UnlockMode(pc.Unlock.Mode), ComputerUnlockMinutes: pc.Unlock.Minutes,
		RdpSignIn: rdp.SignIn, RdpUnlockMode: api.UnlockMode(rdp.Unlock.Mode), RdpUnlockMinutes: rdp.Unlock.Minutes,
		PolicyName: &st.Policy.Name}
	if st.User != nil {
		out.UserId = &st.User.ID
	}
	if st.MicrosoftMFA && deref(b.MicrosoftMfa) {
		// This client knows Microsoft MFA, which needs no setup here.
		out.MicrosoftMfa, out.RequireSetup = ptr(true), false
	}
	for _, t := range st.Policy.AllowedMethods {
		if t == store.MethodMicrosoft {
			continue // nothing to enroll
		}
		out.AllowedMethodTypes = append(out.AllowedMethodTypes, api.MethodType(t))
	}
	for _, m := range st.Methods {
		offline := st.LocalSecretAllowed && st.Primary != nil && m.ID == st.Primary.ID
		out.AvailableMethods = append(out.AvailableMethods, api.ClientMethodInfo{Id: m.ID, Type: api.MethodType(m.Type),
			Name: m.Name, IsPrimary: m.IsPrimary, AllowOfflineCache: offline, AllowLocalSecretStorage: offline,
			TouchPolicy: api.TouchPolicy(m.TouchPolicy)})
	}
	if st.Primary != nil {
		out.PrimaryMethodType = st.Primary.Type
		out.ShowOtpField = !st.SeamlessAuth
	}
	if st.Locked {
		msg := "Too many wrong codes. Try again later or ask your administrator."
		if st.User != nil && !st.User.Enabled {
			msg = "This account is disabled for sign-in."
		}
		out.Message = &msg
	}
	return api.ClientUserStatus200JSONResponse(out), nil
}

func (h *Handler) ClientVerify(ctx context.Context, req api.ClientVerifyRequestObject) (api.ClientVerifyResponseObject, error) {
	b := req.Body
	res, err := h.app.Verify(ctx, machineFrom(ctx), app.VerifyInput{Account: account(b.Username, b.Domain, b.AccountType, b.Sid, b.LapsManaged),
		Code: b.OtpCode, MethodID: deref(b.MethodId), MethodType: deref(b.MethodType), SessionID: deref(b.SessionId),
		RequestOfflineSecret: deref(b.RequestOfflineSecret), TPMAvailable: deref(b.TpmAvailable),
		Technician: deref(b.Technician)}, info(ctx).IP)
	if err != nil {
		return nil, err
	}
	out := api.ClientVerifyResponse{Success: res.Success, RemainingAttempts: res.RemainingAttempts}
	if res.Success {
		out.Message = ptr("Authentication successful")
	} else {
		out.Error, out.Message = &res.Code, &res.Message
	}
	if res.User != nil {
		out.UserId = &res.User.ID
	}
	if res.Method != nil {
		out.MethodId = &res.Method.ID
	}
	if res.LockedUntil != nil {
		out.LockedUntil = res.LockedUntil
		out.LockoutRemainingSeconds = ptr(int(time.Until(*res.LockedUntil).Seconds()))
	}
	if res.OfflineSecret != "" {
		out.OfflineSecret, out.OfflineMethodId, out.OfflineMaxDays = &res.OfflineSecret, &res.Method.ID, &res.OfflineMaxDays
	}
	return api.ClientVerify200JSONResponse(out), nil
}

func (h *Handler) ClientMicrosoftStart(ctx context.Context, req api.ClientMicrosoftStartRequestObject) (api.ClientMicrosoftStartResponseObject, error) {
	b := req.Body
	r, err := h.app.StartMicrosoftMFA(ctx, machineFrom(ctx), account(b.Username, b.Domain, b.AccountType, b.Sid, b.LapsManaged), info(ctx).IP)
	out, err := microsoftSignIn(r, err)
	if err != nil {
		return nil, err
	}
	return api.ClientMicrosoftStart200JSONResponse(out), nil
}

func (h *Handler) ClientMicrosoftContinue(ctx context.Context, req api.ClientMicrosoftContinueRequestObject) (api.ClientMicrosoftContinueResponseObject, error) {
	r, err := h.app.ContinueMicrosoftMFA(machineFrom(ctx), req.Body.TransactionId.String(), deref(req.Body.OtpCode))
	out, err := microsoftSignIn(r, err)
	if err != nil {
		return nil, err
	}
	return api.ClientMicrosoftContinue200JSONResponse(out), nil
}

// microsoftSignIn converts the state of a sign-in. success is false once it
// failed, and when the last code was wrong.
func microsoftSignIn(r *app.MicrosoftSignIn, err error) (api.ClientMicrosoftSignIn, error) {
	if code, msg, ok := clientFailure(err); ok {
		return api.ClientMicrosoftSignIn{Error: &code, Message: &msg, Status: ptr(api.ClientMicrosoftSignInStatusRejected)}, nil
	}
	if err != nil {
		return api.ClientMicrosoftSignIn{}, err
	}
	out := api.ClientMicrosoftSignIn{Success: r.Code == "", TransactionId: &r.ID, Status: ptr(api.ClientMicrosoftSignInStatus(r.Status)),
		LockedUntil: r.LockedUntil, RemainingAttempts: r.RemainingAttempts}
	if r.Code != "" {
		out.Error, out.Message = &r.Code, &r.Message
	}
	if r.URL != "" && r.Status == app.MicrosoftWaiting {
		qr, err := otp.QRModules(r.URL)
		if err != nil {
			return api.ClientMicrosoftSignIn{}, err
		}
		out.Qr = &qr
	}
	return out, nil
}

func (h *Handler) ClientRecoveryCode(ctx context.Context, req api.ClientRecoveryCodeRequestObject) (api.ClientRecoveryCodeResponseObject, error) {
	b := req.Body
	current := ""
	if b.CodeId != nil {
		current = b.CodeId.String()
	}
	var used *app.RecoveryUse
	if u := b.Used; u != nil {
		used = &app.RecoveryUse{Account: account(u.Username, u.Domain, u.AccountType, u.Sid, u.LapsManaged),
			CodeID: u.CodeId.String(), At: time.Unix(u.UsedAt, 0)}
	}
	offer, err := h.app.SyncRecoveryCode(ctx, machineFrom(ctx), current, used, info(ctx).IP)
	if err != nil {
		return nil, err
	}
	out := api.ClientRecoveryCode200JSONResponse{Success: true, CodeId: offer.CodeID}
	if offer.Verifier != "" {
		out.Verifier = &offer.Verifier
	}
	return out, nil
}

func (h *Handler) ClientEnrollOtp(ctx context.Context, req api.ClientEnrollOtpRequestObject) (api.ClientEnrollOtpResponseObject, error) {
	b := req.Body
	in := app.EnrollInput{Account: account(b.Username, b.Domain, b.AccountType, b.Sid, b.LapsManaged), DeviceName: b.DeviceName,
		MethodType: deref(b.MethodType), EnrollmentCode: deref(b.EnrollmentCode)}
	if b.TouchPolicy != nil {
		in.TouchPolicy = strings.ToUpper(string(*b.TouchPolicy))
	}
	p, err := h.app.EnrollOTP(ctx, machineFrom(ctx), in, info(ctx).IP)
	if code, msg, ok := clientFailure(err); ok {
		return api.ClientEnrollOtp200JSONResponse{Success: false, Error: &code, Message: &msg}, nil
	}
	if err != nil {
		return nil, err
	}
	out := api.ClientEnrollOtpResponse{Success: true, Message: ptr("Scan the QR code, then enter a code to finish."),
		MethodId: &p.Method.ID, MethodType: &p.Method.Type, Secret: &p.Secret, QrCodeUri: &p.URI,
		TouchPolicy: ptr(api.TouchPolicy(p.Method.TouchPolicy))}
	if p.QR != "" {
		out.QrCodeImage = &p.QR
	}
	return api.ClientEnrollOtp200JSONResponse(out), nil
}

func (h *Handler) ClientEnrollYubikeyOtp(ctx context.Context, req api.ClientEnrollYubikeyOtpRequestObject) (api.ClientEnrollYubikeyOtpResponseObject, error) {
	b := req.Body
	p, err := h.app.EnrollYubico(ctx, machineFrom(ctx), app.EnrollInput{Account: account(b.Username, b.Domain, b.AccountType, b.Sid, b.LapsManaged),
		DeviceName: b.DeviceName, Slot: deref(b.Slot), EnrollmentCode: deref(b.EnrollmentCode)}, info(ctx).IP)
	if code, msg, ok := clientFailure(err); ok {
		return api.ClientEnrollYubikeyOtp200JSONResponse{Success: false, Error: &code, Message: &msg}, nil
	}
	if err != nil {
		return nil, err
	}
	return api.ClientEnrollYubikeyOtp200JSONResponse{Success: true, Message: ptr("Program the YubiKey, then press its button to finish."),
		MethodId: &p.Method.ID, AesKey: &p.AESKey, PrivateId: &p.PrivateID, Slot: &p.Slot}, nil
}

func (h *Handler) ClientEnrollVerify(ctx context.Context, req api.ClientEnrollVerifyRequestObject) (api.ClientEnrollVerifyResponseObject, error) {
	b := req.Body
	err := h.app.EnrollVerify(ctx, machineFrom(ctx), account(b.Username, b.Domain, b.AccountType, b.Sid, b.LapsManaged), b.MethodId,
		b.OtpCode, info(ctx).IP)
	if code, msg, ok := clientFailure(err); ok {
		return api.ClientEnrollVerify200JSONResponse{Success: false, Error: &code, Message: &msg}, nil
	}
	if err != nil {
		return nil, err
	}
	return api.ClientEnrollVerify200JSONResponse{Success: true, Message: ptr("Second factor registered")}, nil
}

func (h *Handler) ClientEnrollConfirm(ctx context.Context, req api.ClientEnrollConfirmRequestObject) (api.ClientEnrollConfirmResponseObject, error) {
	b := req.Body
	res, code, expires, err := h.app.ConfirmForEnrollment(ctx, machineFrom(ctx), account(b.Username, b.Domain, b.AccountType, b.Sid, b.LapsManaged),
		b.OtpCode, info(ctx).IP)
	if fc, msg, ok := clientFailure(err); ok {
		return api.ClientEnrollConfirm200JSONResponse{Success: false, Error: &fc, Message: &msg}, nil
	}
	if err != nil {
		return nil, err
	}
	if !res.Success {
		return api.ClientEnrollConfirm200JSONResponse{Success: false, Error: &res.Code, Message: &res.Message,
			LockedUntil: res.LockedUntil, RemainingAttempts: res.RemainingAttempts}, nil
	}
	return api.ClientEnrollConfirm200JSONResponse{Success: true, Message: ptr("Second factor confirmed"),
		EnrollmentCode: &code, ExpiresAt: &expires}, nil
}

func (h *Handler) ClientLogs(ctx context.Context, req api.ClientLogsRequestObject) (api.ClientLogsResponseObject, error) {
	ms := machineFrom(ctx)
	for _, e := range req.Body.Entries {
		h.log.Info("client log", "tenant", ms.Tenant.Slug, "machine", ms.Machine.Hostname, "level", e.Level,
			"at", deref(e.At), "message", e.Message)
	}
	return api.ClientLogs200JSONResponse{Success: true}, nil
}
