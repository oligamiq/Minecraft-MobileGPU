#![allow(unsafe_code)]

use std::ffi::c_char;
use std::ptr;

#[allow(non_camel_case_types)]
pub struct mcpg_winusb_swap {
    #[cfg(windows)]
    inner: SwapKind,
}

#[cfg(windows)]
enum SwapKind {
    Direct(winusb_swap::Swap),
    Service(winusb_swap::client::RemoteSwap),
}

#[cfg(windows)]
impl SwapKind {
    fn restore(self) {
        match self {
            SwapKind::Direct(s) => {
                let _ = s.restore();
            }
            SwapKind::Service(s) => {
                let _ = s.restore();
            }
        }
    }
}

fn write_err(err_buf: *mut c_char, err_len: usize, msg: &str) {
    if err_buf.is_null() || err_len == 0 {
        return;
    }
    let bytes = msg.as_bytes();
    let n = bytes.len().min(err_len - 1);
    unsafe {
        ptr::copy_nonoverlapping(bytes.as_ptr(), err_buf.cast::<u8>(), n);
        *err_buf.add(n) = 0;
    }
}

#[cfg(windows)]
mod win_impl {
    use super::*;
    use std::time::Duration;
    use windows::Win32::Devices::DeviceAndDriverInstallation::*;
    use windows::Win32::Devices::Properties::{
        DEVPKEY_Device_Address, DEVPKEY_Device_Service, DEVPROPTYPE,
    };
    use windows::core::HSTRING;

    const APP_NAME: &str = "MinecraftMobileGPU";

    fn present_usb_instances() -> Vec<String> {
        let filter = HSTRING::from("USB");
        let flags = CM_GETIDLIST_FILTER_ENUMERATOR | CM_GETIDLIST_FILTER_PRESENT;
        for _ in 0..3 {
            let mut len = 0u32;
            if unsafe { CM_Get_Device_ID_List_SizeW(&mut len, &filter, flags) } != CR_SUCCESS {
                return Vec::new();
            }
            let mut buf = vec![0u16; len as usize];
            match unsafe { CM_Get_Device_ID_ListW(&filter, &mut buf, flags) } {
                CR_SUCCESS => {
                    return buf
                        .split(|&c| c == 0)
                        .filter(|s| !s.is_empty())
                        .map(String::from_utf16_lossy)
                        .collect();
                }
                CR_BUFFER_SMALL => continue,
                _ => return Vec::new(),
            }
        }
        Vec::new()
    }

    fn device_address(instance_id: &str) -> Option<u32> {
        let id = HSTRING::from(instance_id);
        let mut dn = 0u32;
        if unsafe { CM_Locate_DevNodeW(&mut dn, &id, CM_LOCATE_DEVNODE_NORMAL) } != CR_SUCCESS {
            return None;
        }
        let mut ty = DEVPROPTYPE::default();
        let mut val = 0u32;
        let mut size = std::mem::size_of::<u32>() as u32;
        let r = unsafe {
            CM_Get_DevNode_PropertyW(
                dn,
                &DEVPKEY_Device_Address,
                &mut ty,
                Some((&mut val as *mut u32).cast::<u8>()),
                &mut size,
                0,
            )
        };
        (r == CR_SUCCESS && size == 4).then_some(val)
    }

    fn is_already_winusb(instance_id: &str) -> bool {
        let id = HSTRING::from(instance_id);
        let mut dn = 0u32;
        if unsafe { CM_Locate_DevNodeW(&mut dn, &id, CM_LOCATE_DEVNODE_NORMAL) } != CR_SUCCESS {
            return false;
        }
        let mut ty = DEVPROPTYPE::default();
        let mut size = 0u32;
        unsafe {
            let _ = CM_Get_DevNode_PropertyW(
                dn,
                &DEVPKEY_Device_Service,
                &mut ty,
                None,
                &mut size,
                0,
            );
        }
        if size == 0 {
            return false;
        }
        let mut buf = vec![0u8; size as usize];
        if unsafe {
            CM_Get_DevNode_PropertyW(
                dn,
                &DEVPKEY_Device_Service,
                &mut ty,
                Some(buf.as_mut_ptr()),
                &mut size,
                0,
            )
        } != CR_SUCCESS
        {
            return false;
        }
        let words: Vec<u16> = buf
            .chunks_exact(2)
            .map(|c| u16::from_le_bytes([c[0], c[1]]))
            .collect();
        let svc = String::from_utf16_lossy(
            words.split(|&c| c == 0).next().unwrap_or(&[]),
        );
        svc.eq_ignore_ascii_case("WINUSB")
    }

    fn find_instance(vid: u16, pid: u16, usb_address: u32) -> Option<String> {
        let needle = format!("VID_{vid:04X}&PID_{pid:04X}");
        let all: Vec<String> = present_usb_instances()
            .into_iter()
            .filter(|id| {
                let up = id.to_ascii_uppercase();
                up.contains(&needle) && !up.contains("&MI_")
            })
            .collect();
        if all.is_empty() {
            return None;
        }
        if usb_address != 0 {
            if let Some(exact) = all
                .iter()
                .find(|id| device_address(id) == Some(usb_address))
            {
                return Some(exact.clone());
            }
        }
        if all.len() == 1 {
            return Some(all[0].clone());
        }
        None
    }

    pub fn acquire_instance(instance_id: &str) -> Result<SwapKind, String> {
        match winusb_swap::client::swap_via_service(APP_NAME, instance_id) {
            Ok(s) => Ok(SwapKind::Service(s)),
            Err(svc_err) => match winusb_swap::swap(instance_id, APP_NAME) {
                Ok(s) => match s.wait_device_path(Duration::from_secs(10)) {
                    Ok(_) => Ok(SwapKind::Direct(s)),
                    Err(e) => {
                        let _ = s.restore();
                        Err(format!("WinUSB device wait failed: {e}"))
                    }
                },
                Err(direct_err) => Err(format!(
                    "winusb-swap failed (service: {svc_err}; direct: {direct_err}). Run `winusb-swap.exe install {APP_NAME}` once as Administrator, or run this app as Administrator."
                )),
            },
        }
    }

    pub fn acquire(vid: u16, pid: u16, usb_address: u32) -> Result<SwapKind, String> {
        let id = find_instance(vid, pid, usb_address).ok_or_else(|| {
            format!("USB device instance VID_{vid:04X}&PID_{pid:04X} (addr={usb_address}) not found")
        })?;
        acquire_instance(&id)
    }

    pub fn prepare_accessory() -> Result<Option<SwapKind>, String> {
        let list = winusb_swap::android_accessories();
        let target = list
            .into_iter()
            .find(|id| !id.to_ascii_uppercase().contains("&MI_"))
            .or_else(|| winusb_swap::android_accessories().into_iter().next());
        let Some(id) = target else {
            return Ok(None);
        };
        if is_already_winusb(&id) {
            return Ok(None);
        }
        acquire_instance(&id).map(Some)
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn mcpg_winusb_acquire(
    vid: u16,
    pid: u16,
    usb_address: u32,
    err_buf: *mut c_char,
    err_len: usize,
) -> *mut mcpg_winusb_swap {
    write_err(err_buf, err_len, "");
    #[cfg(windows)]
    {
        match win_impl::acquire(vid, pid, usb_address) {
            Ok(inner) => Box::into_raw(Box::new(mcpg_winusb_swap { inner })),
            Err(e) => {
                write_err(err_buf, err_len, &e);
                ptr::null_mut()
            }
        }
    }
    #[cfg(not(windows))]
    {
        let _ = (vid, pid, usb_address);
        write_err(err_buf, err_len, "winusb-swap is Windows-only");
        ptr::null_mut()
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn mcpg_winusb_prepare_accessory(
    err_buf: *mut c_char,
    err_len: usize,
) -> *mut mcpg_winusb_swap {
    write_err(err_buf, err_len, "");
    #[cfg(windows)]
    {
        match win_impl::prepare_accessory() {
            Ok(Some(inner)) => Box::into_raw(Box::new(mcpg_winusb_swap { inner })),
            Ok(None) => ptr::null_mut(),
            Err(e) => {
                write_err(err_buf, err_len, &e);
                ptr::null_mut()
            }
        }
    }
    #[cfg(not(windows))]
    {
        ptr::null_mut()
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn mcpg_winusb_release(handle: *mut mcpg_winusb_swap) {
    if handle.is_null() {
        return;
    }
    let boxed = unsafe { Box::from_raw(handle) };
    #[cfg(windows)]
    {
        boxed.inner.restore();
    }
    #[cfg(not(windows))]
    {
        let _ = boxed;
    }
}
