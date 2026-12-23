-- A sensor whose last reading had no echo (probe blocked, unplugged, or waste right under it) cannot
-- report a full bin, so the household may report it again (app, USSD, SMS, web).
create or replace function public.has_live_sensor(hid uuid) returns boolean
language sql stable security definer set search_path = public as $$
  select exists (
    select 1 from public.bin_sensors
    where household_id = hid and last_seen_at > now() - interval '3 hours' and last_error is null
  )
$$;
