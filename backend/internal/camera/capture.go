package camera

import (
	"bytes"
	"context"
	"errors"
	"fmt"
	"image/jpeg"
	"io"
	"net/http"
	"net/url"
	"os"
	"path/filepath"
	"time"

	_ "time/tzdata"
)

type Capture struct {
	CameraURL   string
	Username    string
	Password    string
	Directory   string
	TimeZone    string
	WindowStart string
	WindowEnd   string
}

func (c Capture) SaveDaily(ctx context.Context, now time.Time) (bool, error) {
	transport := http.DefaultTransport.(*http.Transport).Clone()
	transport.Proxy = nil
	defer transport.CloseIdleConnections()
	client := http.Client{
		Transport:     transport,
		Timeout:       15 * time.Second,
		CheckRedirect: func(*http.Request, []*http.Request) error { return http.ErrUseLastResponse },
	}
	return c.saveDaily(ctx, now, &client)
}

func (c Capture) saveDaily(ctx context.Context, now time.Time, client *http.Client) (bool, error) {
	if c.Directory == "" || c.Username == "" || c.Password == "" || c.TimeZone == "" {
		return false, errors.New("directory, camera credentials and time zone are required")
	}
	location, err := time.LoadLocation(c.TimeZone)
	if err != nil {
		return false, fmt.Errorf("invalid time zone: %w", err)
	}
	start, startErr := time.Parse("15:04", c.WindowStart)
	end, endErr := time.Parse("15:04", c.WindowEnd)
	if startErr != nil || endErr != nil || !start.Before(end) {
		return false, errors.New("capture window must be within one calendar day, using HH:MM")
	}
	endpoint, err := url.Parse(c.CameraURL)
	if err != nil || (endpoint.Scheme != "https" && endpoint.Scheme != "http") || endpoint.Hostname() == "" ||
		endpoint.User != nil || endpoint.RawQuery != "" || endpoint.Fragment != "" || (endpoint.Path != "" && endpoint.Path != "/") {
		return false, errors.New("camera URL must be an HTTP or HTTPS origin")
	}
	local := now.In(location)
	clock := local.Format("15:04")
	if clock < start.Format("15:04") || clock >= end.Format("15:04") {
		return false, nil
	}
	output := filepath.Join(c.Directory, local.Format(DateFormat)+".jpg")
	if info, err := os.Lstat(output); err == nil {
		if !info.Mode().IsRegular() {
			return false, errors.New("daily photo path is occupied")
		}
		return false, nil
	} else if !os.IsNotExist(err) {
		return false, err
	}

	endpoint.Path = "/cgi-bin/api.cgi"
	endpoint.RawQuery = url.Values{
		"cmd": {"Snap"}, "channel": {"0"}, "rs": {fmt.Sprint(now.UnixNano())},
		"user": {c.Username}, "password": {c.Password},
	}.Encode()
	request, err := http.NewRequestWithContext(ctx, http.MethodGet, endpoint.String(), nil)
	if err != nil {
		return false, errors.New("could not create camera request")
	}
	response, err := client.Do(request)
	if err != nil {
		return false, errors.New("camera snapshot request failed; check network, port and TLS settings")
	}
	defer response.Body.Close()
	if response.StatusCode != http.StatusOK {
		return false, fmt.Errorf("camera snapshot returned HTTP %d", response.StatusCode)
	}
	const maxSize = 16 << 20
	data, err := io.ReadAll(io.LimitReader(response.Body, maxSize+1))
	if err != nil || len(data) > maxSize {
		return false, errors.New("camera snapshot could not be read or exceeds 16 MiB")
	}
	config, err := jpeg.DecodeConfig(bytes.NewReader(data))
	if err != nil || config.Width > 8192 || config.Height > 8192 {
		return false, errors.New("camera did not return a supported JPEG; check snapshot credentials")
	}
	if _, err := jpeg.Decode(bytes.NewReader(data)); err != nil {
		return false, errors.New("camera returned an incomplete or invalid JPEG")
	}
	if err := os.MkdirAll(c.Directory, 0700); err != nil {
		return false, err
	}
	file, err := os.CreateTemp(c.Directory, ".capture-*")
	if err != nil {
		return false, err
	}
	defer os.Remove(file.Name())
	_, writeErr := file.Write(data)
	closeErr := file.Close()
	if err := errors.Join(writeErr, closeErr); err != nil {
		return false, err
	}
	// Publish the complete image atomically, without replacing a concurrent capture.
	if err := os.Link(file.Name(), output); os.IsExist(err) {
		return false, nil
	} else if err != nil {
		return false, err
	}
	return true, nil
}
