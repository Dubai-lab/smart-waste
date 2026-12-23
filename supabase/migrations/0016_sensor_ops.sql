-- Bin sensors: report interval set from the website, firmware version, signal, and "no echo" status.
-- Firmware images for over-the-air updates live in the private storage bucket "firmware"
-- (bin-sensor/latest.json + bin-sensor/latest.bin, uploaded by scripts/fw-publish.mjs, served by the API).

alter table public.bin_sensors
  add column report_interval_s int not null default 1800 check (report_interval_s between 10 and 86400),
  add column fw_version int,
  add column last_rssi int,
  add column last_error text;   -- 'no_echo' when the last reading had no echo; null when it measured

grant select (report_interval_s, fw_version, last_rssi, last_error) on public.bin_sensors to authenticated;

insert into storage.buckets (id, name, public) values ('firmware', 'firmware', false)
on conflict (id) do nothing;
